// 하는 일: 전역 단축키를 읽고 바꿔요 (sb/keys.py 를 옮김). kglobalaccel 에 busctl 로 묻고, 키를 바꾸면 로그아웃 없이 바로 적용돼요.
// 부르는 곳: settings ShortcutEdit.qml 이 "sb.keys.<함수>" 로 불러요 (SB_FN 표), sbcli (시험).
//
// D-Bus (KF6 kglobalacceld, via `busctl --user --json=short call org.kde.kglobalaccel ...` as keys.py):
//   /kglobalaccel org.kde.KGlobalAccel: allComponents, setForeignShortcutKeys(as a(ai)), shortcutKeys(as),
//   doRegister(as), unregister(ss), blockGlobalShortcuts(b); /component/<n> org.kde.kglobalaccel.Component:
//   allShortcutInfos. Key ints <-> portable names reimplement QKeySequence (PortableText, Qt 6.12 table).
#include "keys.h"

#include <clocale>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <locale.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sys/time.h>
#include <unistd.h>
#include <cerrno>
#include <wctype.h>
#include <algorithm>

namespace ds::settings::sb::keys {

namespace {

const char *const DEST = "org.kde.kglobalaccel";
const char *const KGA = "org.kde.KGlobalAccel";
const char *const COMP = "org.kde.kglobalaccel.Component";
const char *const SKEL = "/etc/skel/.config/kglobalshortcutsrc";
const char *const CMD_PREFIX = "delayos-cmd-";

constexpr int64_t SHIFT = 0x02000000, CTRL = 0x04000000, ALT = 0x08000000, META = 0x10000000, KEYPAD = 0x20000000;
constexpr int64_t KEYMASK = 0x01FFFFFF, UNKNOWN = 0x01FFFFFF;
const std::pair<int64_t, const char *> MODS[] = {{META, "Meta"}, {CTRL, "Ctrl"}, {ALT, "Alt"}, {SHIFT, "Shift"}};

const char *modkey(int64_t key) {
    switch (key) {
    case 0x01000020: return "Shift";
    case 0x01000021: return "Ctrl";
    case 0x01000022: return "Meta";
    case 0x01000023: return "Alt";
    }
    return nullptr;
}

// ---------------------------------------------------------------- unicode bits (Python str semantics)

locale_t cutf8() {
    static locale_t l = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    return l;
}
uint32_t uupper(uint32_t c) {
    if (c < 128) return (c >= 'a' && c <= 'z') ? c - 32 : c;
    locale_t l = cutf8();
    return l ? (uint32_t)towupper_l((wint_t)c, l) : c;
}
uint32_t ulower(uint32_t c) {
    if (c < 128) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
    locale_t l = cutf8();
    return l ? (uint32_t)towlower_l((wint_t)c, l) : c;
}
void put8(std::string &o, uint32_t c) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
    else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 0x3F)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
}
// decode UTF-8 to code points (an invalid byte is taken as itself)
std::vector<uint32_t> u32(std::string_view s) {
    std::vector<uint32_t> o;
    for (size_t i = 0; i < s.size();) {
        unsigned char b = s[i];
        int n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
        if (n == 0 || i + n > s.size()) { o.push_back(b); i++; continue; }
        uint32_t c = n == 1 ? b : n == 2 ? (b & 0x1F) : n == 3 ? (b & 0x0F) : (b & 0x07);
        bool good = true;
        for (int k = 1; k < n; k++) {
            unsigned char x = s[i + k];
            if ((x & 0xC0) != 0x80) { good = false; break; }
            c = (c << 6) | (x & 0x3F);
        }
        if (!good) { o.push_back(b); i++; continue; }
        o.push_back(c);
        i += n;
    }
    return o;
}
std::string u8(const std::vector<uint32_t> &v, size_t from = 0, size_t to = (size_t)-1) {
    std::string o;
    for (size_t i = from; i < v.size() && i < to; i++) put8(o, v[i]);
    return o;
}
std::string pylower(std::string_view s) {
    auto v = u32(s);
    for (auto &c : v) c = ulower(c);
    return u8(v);
}
bool pyspace(uint32_t c) {     // str.isspace()
    return (c >= 9 && c <= 13) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
std::string pystrip(std::string_view s) {
    auto v = u32(s);
    size_t a = 0, b = v.size();
    while (a < b && pyspace(v[a])) a++;
    while (b > a && pyspace(v[b - 1])) b--;
    return u8(v, a, b);
}
std::vector<std::string> pysplit(std::string_view s) {    // str.split()
    auto v = u32(s);
    std::vector<std::string> o;
    size_t i = 0;
    while (i < v.size()) {
        while (i < v.size() && pyspace(v[i])) i++;
        size_t j = i;
        while (j < v.size() && !pyspace(v[j])) j++;
        if (j > i) o.push_back(u8(v, i, j));
        i = j;
    }
    return o;
}

// lines of a text file read in Python text mode (universal newlines), without the line ends
std::vector<std::string> text_lines(std::string_view t) {
    std::vector<std::string> o;
    std::string cur;
    bool open = false;
    for (size_t i = 0; i < t.size(); i++) {
        char c = t[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < t.size() && t[i + 1] == '\n') i++;
            o.push_back(std::move(cur));
            cur.clear();
            open = false;
        } else {
            cur += c;
            open = true;
        }
    }
    if (open) o.push_back(std::move(cur));
    return o;
}
bool valid_utf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char b = s[i];
        int n = b < 0x80 ? 1 : (b >= 0xC2 && b <= 0xDF) ? 2 : (b >> 4) == 14 ? 3 : (b >= 0xF0 && b <= 0xF4) ? 4 : 0;
        if (n == 0 || i + n > s.size()) return false;
        uint32_t c = n == 1 ? b : n == 2 ? (b & 0x1F) : n == 3 ? (b & 0x0F) : (b & 0x07);
        for (int k = 1; k < n; k++) {
            unsigned char x = s[i + k];
            if ((x & 0xC0) != 0x80) return false;
            c = (c << 6) | (x & 0x3F);
        }
        if ((n == 3 && (c < 0x800 || (c >= 0xD800 && c <= 0xDFFF))) || (n == 4 && (c < 0x10000 || c > 0x10FFFF))) return false;
        i += n;
    }
    return true;
}

// int(x) as Python (str with surrounding whitespace, sign, underscores between digits; float truncated)
bool pyint(const Json &j, int64_t &out) {
    switch (j.type()) {
    case Json::Int: case Json::Bool: out = j.i(); return true;
    case Json::Num: {
        double d = j.d();
        if (d != d || d > 9.2e18 || d < -9.2e18) return false;
        out = (int64_t)d;
        return true;
    }
    case Json::Str: {
        std::string t = pystrip(j.s());
        size_t i = 0;
        bool neg = false;
        if (i < t.size() && (t[i] == '+' || t[i] == '-')) neg = t[i++] == '-';
        if (i >= t.size()) return false;
        int64_t v = 0;
        bool prev_digit = false;
        for (; i < t.size(); i++) {
            char c = t[i];
            if (c == '_' && prev_digit && i + 1 < t.size() && t[i + 1] >= '0' && t[i + 1] <= '9') { prev_digit = false; continue; }
            if (c < '0' || c > '9') return false;
            if (v > (INT64_MAX - 9) / 10) return false;
            v = v * 10 + (c - '0');
            prev_digit = true;
        }
        out = neg ? -v : v;
        return true;
    }
    default: return false;
    }
}
// str(x) as Python, for "%s" formatting of what the page sent
std::string pystr(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Null: return "None";
    case Json::Bool: return j.b() ? "True" : "False";
    case Json::Int: return std::to_string(j.i());
    default: return j.dump();
    }
}
// Python re `^...$` also matches before one trailing "\n"
std::string_view re_body(std::string_view s) { return (!s.empty() && s.back() == '\n') ? s.substr(0, s.size() - 1) : s; }

bool cmd_name_ok(std::string_view f) {      // ^delayos-cmd-[0-9a-f]{1,16}\.desktop$
    f = re_body(f);
    if (f.size() < 12 + 8 || !starts(f, CMD_PREFIX) || !ends(f, ".desktop")) return false;
    std::string_view h = f.substr(12, f.size() - 12 - 8);
    if (h.empty() || h.size() > 16) return false;
    for (char c : h) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// ---------------------------------------------------------------- Qt key names (QKeySequence, PortableText)

struct KeyName { int64_t key; const char *name; };
// Qt 6 keyname[] (qkeysequence.cpp): the first entry of a key is its name; the tail entries are spellings
// fromString also takes. F1..F35 and character keys are made by rule, as Qt does.
const KeyName KEYNAMES[] = {
    {0x00000020, "Space"},
    {0x01000000, "Esc"},
    {0x01000001, "Tab"},
    {0x01000002, "Backtab"},
    {0x01000003, "Backspace"},
    {0x01000004, "Return"},
    {0x01000005, "Enter"},
    {0x01000006, "Ins"},
    {0x01000007, "Del"},
    {0x01000008, "Pause"},
    {0x01000009, "Print"},
    {0x0100000a, "SysReq"},
    {0x0100000b, "Clear"},
    {0x01000010, "Home"},
    {0x01000011, "End"},
    {0x01000012, "Left"},
    {0x01000013, "Up"},
    {0x01000014, "Right"},
    {0x01000015, "Down"},
    {0x01000016, "PgUp"},
    {0x01000017, "PgDown"},
    {0x01000020, "Shift"},
    {0x01000021, "Control"},
    {0x01000022, "Meta"},
    {0x01000023, "Alt"},
    {0x01000024, "CapsLock"},
    {0x01000025, "NumLock"},
    {0x01000026, "ScrollLock"},
    {0x01000055, "Menu"},
    {0x01000058, "Help"},
    {0x01000061, "Back"},
    {0x01000062, "Forward"},
    {0x01000063, "Stop"},
    {0x01000064, "Refresh"},
    {0x01000070, "Volume Down"},
    {0x01000071, "Volume Mute"},
    {0x01000072, "Volume Up"},
    {0x01000073, "Bass Boost"},
    {0x01000074, "Bass Up"},
    {0x01000075, "Bass Down"},
    {0x01000076, "Treble Up"},
    {0x01000077, "Treble Down"},
    {0x01000080, "Media Play"},
    {0x01000081, "Media Stop"},
    {0x01000082, "Media Previous"},
    {0x01000083, "Media Next"},
    {0x01000084, "Media Record"},
    {0x01000085, "Media Pause"},
    {0x01000086, "Toggle Media Play/Pause"},
    {0x01000090, "Home Page"},
    {0x01000091, "Favorites"},
    {0x01000092, "Search"},
    {0x01000093, "Standby"},
    {0x01000094, "Open URL"},
    {0x010000a0, "Launch Mail"},
    {0x010000a1, "Launch Media"},
    {0x010000a2, "Launch (0)"},
    {0x010000a3, "Launch (1)"},
    {0x010000a4, "Launch (2)"},
    {0x010000a5, "Launch (3)"},
    {0x010000a6, "Launch (4)"},
    {0x010000a7, "Launch (5)"},
    {0x010000a8, "Launch (6)"},
    {0x010000a9, "Launch (7)"},
    {0x010000aa, "Launch (8)"},
    {0x010000ab, "Launch (9)"},
    {0x010000ac, "Launch (A)"},
    {0x010000ad, "Launch (B)"},
    {0x010000ae, "Launch (C)"},
    {0x010000af, "Launch (D)"},
    {0x010000b0, "Launch (E)"},
    {0x010000b1, "Launch (F)"},
    {0x010000b2, "Monitor Brightness Up"},
    {0x010000b3, "Monitor Brightness Down"},
    {0x010000b4, "Keyboard Light On/Off"},
    {0x010000b5, "Keyboard Brightness Up"},
    {0x010000b6, "Keyboard Brightness Down"},
    {0x010000b7, "Power Off"},
    {0x010000b8, "Wake Up"},
    {0x010000b9, "Eject"},
    {0x010000ba, "Screensaver"},
    {0x010000bb, "WWW"},
    {0x010000bc, "Memo"},
    {0x010000bd, "LightBulb"},
    {0x010000be, "Shop"},
    {0x010000bf, "History"},
    {0x010000c0, "Add Favorite"},
    {0x010000c1, "Hot Links"},
    {0x010000c2, "Adjust Brightness"},
    {0x010000c3, "Finance"},
    {0x010000c4, "Community"},
    {0x010000c5, "Media Rewind"},
    {0x010000c6, "Back Forward"},
    {0x010000c7, "Application Left"},
    {0x010000c8, "Application Right"},
    {0x010000c9, "Book"},
    {0x010000ca, "CD"},
    {0x010000cb, "Calculator"},
    {0x010000cc, "To-do list"},
    {0x010000cd, "Clear Grab"},
    {0x010000ce, "Close"},
    {0x010000cf, "Copy"},
    {0x010000d0, "Cut"},
    {0x010000d1, "Display"},
    {0x010000d2, "DOS"},
    {0x010000d3, "Documents"},
    {0x010000d4, "Spreadsheet"},
    {0x010000d5, "Browser"},
    {0x010000d6, "Game"},
    {0x010000d7, "Go"},
    {0x010000d8, "iTouch"},
    {0x010000d9, "Logoff"},
    {0x010000da, "Market"},
    {0x010000db, "Meeting"},
    {0x010000dc, "Keyboard Menu"},
    {0x010000dd, "Menu PB"},
    {0x010000de, "My Sites"},
    {0x010000df, "News"},
    {0x010000e0, "Home Office"},
    {0x010000e1, "Option"},
    {0x010000e2, "Paste"},
    {0x010000e3, "Phone"},
    {0x010000e4, "Calendar"},
    {0x010000e5, "Reply"},
    {0x010000e6, "Reload"},
    {0x010000e7, "Rotate Windows"},
    {0x010000e8, "Rotation PB"},
    {0x010000e9, "Rotation KB"},
    {0x010000ea, "Save"},
    {0x010000eb, "Send"},
    {0x010000ec, "Spellchecker"},
    {0x010000ed, "Split Screen"},
    {0x010000ee, "Support"},
    {0x010000ef, "Task Panel"},
    {0x010000f0, "Terminal"},
    {0x010000f1, "Tools"},
    {0x010000f2, "Travel"},
    {0x010000f3, "Video"},
    {0x010000f4, "Word Processor"},
    {0x010000f5, "XFer"},
    {0x010000f6, "Zoom In"},
    {0x010000f7, "Zoom Out"},
    {0x010000f8, "Away"},
    {0x010000f9, "Messenger"},
    {0x010000fa, "WebCam"},
    {0x010000fb, "Mail Forward"},
    {0x010000fc, "Pictures"},
    {0x010000fd, "Music"},
    {0x010000fe, "Battery"},
    {0x010000ff, "Bluetooth"},
    {0x01000100, "Wireless"},
    {0x01000101, "Ultra Wide Band"},
    {0x01000102, "Media Fast Forward"},
    {0x01000103, "Audio Repeat"},
    {0x01000104, "Audio Random Play"},
    {0x01000105, "Subtitle"},
    {0x01000106, "Audio Cycle Track"},
    {0x01000107, "Time"},
    {0x01000108, "Hibernate"},
    {0x01000109, "View"},
    {0x0100010a, "Top Menu"},
    {0x0100010b, "Power Down"},
    {0x0100010c, "Suspend"},
    {0x0100010d, "Adjust contrast"},
    {0x0100010e, "Launch (G)"},
    {0x0100010f, "Launch (H)"},
    {0x01000110, "Touchpad Toggle"},
    {0x01000111, "Touchpad On"},
    {0x01000112, "Touchpad Off"},
    {0x01000113, "Microphone Mute"},
    {0x01000114, "Red"},
    {0x01000115, "Green"},
    {0x01000116, "Yellow"},
    {0x01000117, "Blue"},
    {0x01000118, "Channel Up"},
    {0x01000119, "Channel Down"},
    {0x0100011a, "Guide"},
    {0x0100011b, "Info"},
    {0x0100011c, "Settings"},
    {0x0100011d, "Microphone Volume Up"},
    {0x0100011e, "Microphone Volume Down"},
    {0x0100011f, "Keyboard"},
    {0x01000120, "New"},
    {0x01000121, "Open"},
    {0x01000122, "Find"},
    {0x01000123, "Undo"},
    {0x01000124, "Redo"},
    {0x01001121, "Kanji"},
    {0x01001122, "Muhenkan"},
    {0x01001123, "Henkan"},
    {0x01001124, "Romaji"},
    {0x01001125, "Hiragana"},
    {0x01001126, "Katakana"},
    {0x01001127, "Hiragana Katakana"},
    {0x01001128, "Zenkaku"},
    {0x01001129, "Hankaku"},
    {0x0100112a, "Zenkaku Hankaku"},
    {0x0100112b, "Touroku"},
    {0x0100112c, "Massyo"},
    {0x0100112d, "Kana Lock"},
    {0x0100112e, "Kana Shift"},
    {0x0100112f, "Eisu Shift"},
    {0x01001130, "Eisu toggle"},
    {0x01001131, "Hangul"},
    {0x01001132, "Hangul Start"},
    {0x01001133, "Hangul End"},
    {0x01001134, "Hangul Hanja"},
    {0x01001135, "Hangul Jamo"},
    {0x01001136, "Hangul Romaja"},
    {0x01001137, "Code input"},
    {0x01001138, "Hangul Jeonja"},
    {0x01001139, "Hangul Banja"},
    {0x0100113a, "Hangul PreHanja"},
    {0x0100113b, "Hangul PostHanja"},
    {0x0100113d, "Multiple Candidate"},
    {0x0100113e, "Previous Candidate"},
    {0x0100113f, "Hangul Special"},
    {0x01010000, "Select"},
    {0x01010001, "Yes"},
    {0x01010002, "No"},
    {0x01020001, "Cancel"},
    {0x01020002, "Printer"},
    {0x01020003, "Execute"},
    {0x01020004, "Sleep"},
    {0x01020005, "Play"},
    {0x01020006, "Zoom"},
    {0x0102000a, "Exit"},
    {0x01100000, "Context1"},
    {0x01100001, "Context2"},
    {0x01100002, "Context3"},
    {0x01100003, "Context4"},
    {0x01100004, "Call"},
    {0x01100005, "Hangup"},
    {0x01100006, "Flip"},
    {0x01100007, "Toggle Call/Hangup"},
    {0x01100008, "Voice Dial"},
    {0x01100009, "Last Number Redial"},
    {0x01100020, "Camera Shutter"},
    {0x01100021, "Camera Focus"},
    // more spellings fromString takes
    {0x01000009, "Print Screen"},
    {0x01000016, "Page Up"},
    {0x01000017, "Page Down"},
    {0x01000024, "Caps Lock"},
    {0x01000025, "Num Lock"},
    {0x01000025, "Number Lock"},
    {0x01000026, "Scroll Lock"},
    {0x01000006, "Insert"},
    {0x01000007, "Delete"},
    {0x01000000, "Escape"},
    {0x0100000a, "System Request"},
};
constexpr int64_t KEY_F1 = 0x01000030, KEY_F35 = 0x01000052, KEY_ESC = 0x01000000, KEY_SPACE = 0x20;

// QChar(key).toUpper(), or the UTF-16 pair Qt makes for a bigger value (a lone surrogate is dropped, as toUtf8)
std::string char_name(int64_t key) {
    std::string o;
    if (key < 0x10000) {
        if (key >= 0xD800 && key <= 0xDFFF) return o;
        put8(o, uupper((uint32_t)key));
        return o;
    }
    uint32_t hi = (uint32_t)(((key >> 10) + 0xD7C0) & 0xFFFF);
    uint32_t lo = (uint32_t)((key % 0x400) + 0xDC00);
    if (hi >= 0xD800 && hi <= 0xDBFF) put8(o, 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00));
    else if (hi < 0xDC00 || hi > 0xDFFF) put8(o, hi);
    return o;
}

std::string qt_key_name(int64_t key) {
    if (key && key < KEY_ESC && key != KEY_SPACE) return char_name(key);
    if (key >= KEY_F1 && key <= KEY_F35) return "F" + std::to_string(key - KEY_F1 + 1);
    for (auto &k : KEYNAMES) if (k.key == key) return k.name;
    return char_name(key);
}

void add_key(std::string &s, const std::string &k) {
    if (!s.empty()) s += '+';
    s += k;
}

// QString::toInt (base 10)
bool qt_toint(std::string_view s, int &out) {
    std::string t = strip(s);
    if (t.empty()) return false;
    char *end = nullptr;
    errno = 0;
    long v = strtol(t.c_str(), &end, 10);
    if (errno || !end || *end || v < -2147483647L - 1 || v > 2147483647L) return false;
    out = (int)v;
    return true;
}

// QKeySequencePrivate::decodeString (PortableText)
int64_t decode_key(const std::string &part) {
    static const std::pair<const char *, int64_t> modifs[] = {
        {"ctrl+", CTRL}, {"shift+", SHIFT}, {"alt+", ALT}, {"meta+", META}, {"num+", KEYPAD}};
    std::string accel = pylower(part);
    int64_t ret = 0;
    size_t i = 0, last = 0;
    bool plus_key = false;                                       // a "+" token: the key is "+"
    while ((i = accel.find('+', i + 1)) != std::string::npos) {
        std::string_view sub = std::string_view(accel).substr(last, i - last + 1);
        while (sub.size() > 1 && sub[size_t{0}] == ' ') sub = sub.substr(1);
        if (sub.size() == 1) {
            // only a single "+" at the end of the key (spaces may follow)
            if (accel.find_first_not_of(' ', i + 1) != std::string::npos) return UNKNOWN;
            plus_key = true;
        } else {
            std::string name;                                    // Qt takes "M eta +" as "meta+"
            for (char c : sub) if (c != ' ') name += c;
            bool valid = false;
            for (auto &m : modifs) if (name == m.first) { ret |= m.second; valid = true; break; }
            if (!valid) return UNKNOWN;
        }
        last = i + 1;
    }
    if (plus_key) return ret | '+';
    std::string_view ref = accel;
    if (accel.size() >= 2) {
        size_t p = accel.rfind('+', accel.size() - 2);       // so that Ctrl++ works
        if (p != std::string::npos && p > 0) ref = ref.substr(p + 1);
    }
    std::string trimmed;
    if (ref.size() > 1) {                                        // "Meta+ " is Meta+Space, "Meta+ F3 " is Meta+F3
        trimmed = strip(ref);
        ref = trimmed;
    }
    auto cps = u32(ref);
    int fnum = 0;
    if (cps.size() == 1 && cps[size_t{0}] < 0x10000) {                   // one QChar (a bigger one is two)
        ret |= uupper(cps[size_t{0}]) & 0xFFFF;
    } else if (!cps.empty() && cps[size_t{0}] == 'f' && qt_toint(ref.substr(1), fnum) && fnum >= 1 && fnum <= 35) {
        ret |= KEY_F1 + fnum - 1;
    } else {
        bool found = false;
        for (auto &k : KEYNAMES) {
            if (ref == lower(k.name)) { ret |= k.key; found = true; break; }
        }
        if (!found) return UNKNOWN;
    }
    return ret;
}

// QKeySequence::fromString: the keys of the sequence (at most 4)
std::vector<int64_t> decode_seq(std::string keyseq) {
    std::vector<int64_t> keys;
    while (!keyseq.empty() && keys.size() < 4) {
        size_t p = keyseq.find(',');
        size_t diff = 0;
        if (p != std::string::npos) {
            if (p == keyseq.size() - 1) {
                p = std::string::npos;                           // a last comma: "Ctrl+,"
            } else {
                if (keyseq[p + 1] == ',') p++;                   // "Ctrl+,, Shift+,,"
                if (p + 1 < keyseq.size() && keyseq[p + 1] == ' ') { diff = 1; p++; }
            }
        }
        std::string part = p == std::string::npos ? keyseq : keyseq.substr(0, p - diff);
        keyseq = p == std::string::npos ? std::string() : keyseq.substr(p + 1);
        keys.push_back(part.empty() ? 0 : decode_key(part));
    }
    size_t n = 0;                                                // count(): keys up to the first 0
    while (n < keys.size() && keys[n]) n++;
    keys.resize(n);
    return keys;
}

} // namespace

std::string key_name(int64_t code) {
    int64_t key = code & KEYMASK;
    const char *mk = modkey(key);
    if (key == 0 || mk) {                                        // a modifier alone (Meta = Start)
        std::vector<std::string> parts;
        for (auto &[m, n] : MODS) if (code & m) parts.push_back(n);
        if (key) {
            bool in = false;
            for (auto &p : parts) if (p == mk) in = true;
            if (!in) parts.push_back(mk);
        }
        return join(parts, "+");
    }
    if (key == UNKNOWN) return "";
    std::string s;
    for (auto &[m, n] : MODS) if ((code & m) == m) add_key(s, n);
    if ((code & KEYPAD) == KEYPAD) add_key(s, "Num");
    add_key(s, qt_key_name(key));
    return s;
}

int64_t key_code(const std::string &name0, bool *mod_only) {
    if (mod_only) *mod_only = false;
    std::string name = pystrip(name0);
    if (name.empty() || name == "none") return 0;
    bool all_mods = true;
    for (auto &p : split(name, '+'))
        if (p != "Meta" && p != "Ctrl" && p != "Alt" && p != "Shift") { all_mods = false; break; }
    if (all_mods) {
        if (mod_only) *mod_only = true;
        return 0;
    }
    auto seq = decode_seq(name);
    if (seq.size() != 1) return 0;
    int64_t code = seq[0];
    if ((code & KEYMASK) == 0 || (code & KEYMASK) == UNKNOWN) return 0;
    return code;
}

namespace {

std::vector<std::string> names(const std::vector<int64_t> &codes) {
    std::vector<std::string> o;
    for (auto c : codes) {
        std::string n = key_name(c);
        if (!n.empty()) o.push_back(std::move(n));
    }
    return o;
}

// Korean names of the actions we know (Windows 11 Settings wording, as on the 키보드 단축키 page)
using KoMap = std::vector<std::pair<const char *, std::vector<std::pair<const char *, const char *>>>>;
const KoMap &KO() {
    static const KoMap m = {
        {"kwin", {
            {"Overview", "작업 보기"},
            {"Grid View", "격자 보기"},
            {"Walk Through Windows", "창 전환"},
            {"Walk Through Windows (Reverse)", "창 전환 (반대 방향)"},
            {"Walk Through Windows of Current Application", "같은 앱의 창 전환"},
            {"Walk Through Windows of Current Application (Reverse)", "같은 앱의 창 전환 (반대 방향)"},
            {"Window Close", "창 닫기"},
            {"Kill Window", "응답 없는 창 강제 종료"},
            {"Window Maximize", "창 최대화"},
            {"Window Maximize Vertical", "세로로 최대화"},
            {"Window Maximize Horizontal", "가로로 최대화"},
            {"Window Minimize", "창 최소화"},
            {"Window Fullscreen", "전체 화면"},
            {"Window Above Other Windows", "항상 위에 표시"},
            {"Window Below Other Windows", "항상 아래에 표시"},
            {"Window Operations Menu", "창 메뉴"},
            {"Window Move", "창 이동"},
            {"Window Resize", "창 크기 조절"},
            {"Window Quick Tile Left", "화면 왼쪽 절반에 맞추기"},
            {"Window Quick Tile Right", "화면 오른쪽 절반에 맞추기"},
            {"Window Quick Tile Top", "화면 위쪽 절반에 맞추기"},
            {"Window Quick Tile Bottom", "화면 아래쪽 절반에 맞추기"},
            {"Window Quick Tile Top Left", "화면 왼쪽 위에 맞추기"},
            {"Window Quick Tile Top Right", "화면 오른쪽 위에 맞추기"},
            {"Window Quick Tile Bottom Left", "화면 왼쪽 아래에 맞추기"},
            {"Window Quick Tile Bottom Right", "화면 오른쪽 아래에 맞추기"},
            {"Window to Next Screen", "다음 모니터로 옮기기"},
            {"Window to Previous Screen", "이전 모니터로 옮기기"},
            {"Window One Screen Up", "위쪽 모니터로 옮기기"},
            {"Window One Screen Down", "아래쪽 모니터로 옮기기"},
            {"Window One Screen to the Left", "왼쪽 모니터로 옮기기"},
            {"Window One Screen to the Right", "오른쪽 모니터로 옮기기"},
            {"Window to Next Desktop", "창을 다음 데스크톱으로"},
            {"Window to Previous Desktop", "창을 이전 데스크톱으로"},
            {"Edit Tiles", "창 배치 레이아웃 편집"},
            {"Show Desktop", "바탕 화면 보기"},
            {"Switch to Next Desktop", "다음 데스크톱으로 전환"},
            {"Switch to Previous Desktop", "이전 데스크톱으로 전환"},
            {"Switch One Desktop to the Left", "왼쪽 데스크톱으로 전환"},
            {"Switch One Desktop to the Right", "오른쪽 데스크톱으로 전환"},
            {"Switch One Desktop Up", "위쪽 데스크톱으로 전환"},
            {"Switch One Desktop Down", "아래쪽 데스크톱으로 전환"},
            {"Switch to Desktop 1", "데스크톱 1로 전환"},
            {"Switch to Desktop 2", "데스크톱 2로 전환"},
            {"Switch to Desktop 3", "데스크톱 3으로 전환"},
            {"Switch to Desktop 4", "데스크톱 4로 전환"},
            {"Switch to Next Screen", "다음 모니터로 포커스 이동"},
            {"Switch to Previous Screen", "이전 모니터로 포커스 이동"},
            {"Activate Window Demanding Attention", "알림이 온 창으로 전환"},
            {"Expose", "현재 데스크톱의 창 모두 보기"},
            {"ExposeAll", "모든 데스크톱의 창 보기"},
            {"ExposeClass", "같은 앱의 창 보기"},
            {"Invert", "색 반전"},
            {"InvertWindow", "창 색 반전"},
            {"MoveMouseToFocus", "마우스를 활성 창으로 옮기기"},
            {"MoveMouseToCenter", "마우스를 화면 가운데로 옮기기"},
            {"view_zoom_in", "돋보기 확대"},
            {"view_zoom_out", "돋보기 축소"},
            {"view_actual_size", "돋보기 끄기 (원래 크기)"},
            {"DelayOS Restore or Minimize", "창 복원 또는 최소화"},
            {"DelayOS Minimize All", "모든 창 최소화"},
            {"DelayOS Restore Minimized", "최소화한 창 복원"},
            {"DelayOS Minimize Others", "다른 창 모두 최소화"},
            {"DelayOS New Desktop", "새 데스크톱"},
            {"DelayOS Close Desktop", "현재 데스크톱 닫기"},
        }},
        {"plasmashell", {
            {"activate application launcher", "시작 메뉴"},
            {"show dashboard", "바탕 화면 위젯 보기"},
            {"show-on-mouse-pos", "클립보드 항목을 마우스 위치에 표시 (KDE)"},
            {"clipboard_action", "클립보드 자동 동작 메뉴 (KDE)"},
            {"repeat_action", "클립보드 동작 다시 실행 (KDE)"},
            {"clear-history", "클립보드 기록 지우기"},
            {"cycleNextAction", "다음 클립보드 항목"},
            {"cyclePrevAction", "이전 클립보드 항목"},
            {"manage activities", "활동 전환기 (KDE)"},
            {"next activity", "다음 활동 (KDE)"},
            {"previous activity", "이전 활동 (KDE)"},
            {"stop current activity", "현재 활동 끝내기 (KDE)"},
            {"show system tray", "시스템 트레이 보기"},
            {"cycle-panels", "패널로 포커스 이동"},
            {"toggle do not disturb", "방해 금지 켜기 또는 끄기"},
            {"activate task manager entry 1", "작업 관리자 항목 1 (KDE)"},
            {"activate task manager entry 2", "작업 관리자 항목 2 (KDE)"},
            {"activate task manager entry 3", "작업 관리자 항목 3 (KDE)"},
            {"activate task manager entry 4", "작업 관리자 항목 4 (KDE)"},
            {"activate task manager entry 5", "작업 관리자 항목 5 (KDE)"},
            {"activate task manager entry 6", "작업 관리자 항목 6 (KDE)"},
            {"activate task manager entry 7", "작업 관리자 항목 7 (KDE)"},
            {"activate task manager entry 8", "작업 관리자 항목 8 (KDE)"},
            {"activate task manager entry 9", "작업 관리자 항목 9 (KDE)"},
            {"activate task manager entry 10", "작업 관리자 항목 10 (KDE)"},
        }},
        {"ksmserver", {
            {"Lock Session", "PC 잠금"},
            {"Log Out", "잠금, 로그아웃, 다시 시작, 시스템 종료 화면"},
            {"LogOut", "로그아웃"},
            {"Reboot", "다시 시작"},
            {"Shut Down", "시스템 종료"},
            {"Log Out Without Confirmation", "확인 없이 로그아웃"},
            {"Reboot Without Confirmation", "확인 없이 다시 시작"},
            {"Halt Without Confirmation", "확인 없이 시스템 종료"},
        }},
        {"kmix", {
            {"mute", "음소거"},
            {"increase_volume", "볼륨 높이기"},
            {"decrease_volume", "볼륨 낮추기"},
            {"increase_volume_small", "볼륨 조금 높이기"},
            {"decrease_volume_small", "볼륨 조금 낮추기"},
            {"mic_mute", "마이크 켜기 또는 끄기"},
            {"increase_microphone_volume", "마이크 볼륨 높이기"},
            {"decrease_microphone_volume", "마이크 볼륨 낮추기"},
        }},
        {"mediacontrol", {
            {"playpausemedia", "재생 또는 일시 중지"},
            {"playmedia", "재생"},
            {"pausemedia", "일시 중지"},
            {"stopmedia", "정지"},
            {"nextmedia", "다음 곡"},
            {"previousmedia", "이전 곡"},
            {"mediavolumeup", "미디어 볼륨 높이기"},
            {"mediavolumedown", "미디어 볼륨 낮추기"},
        }},
        {"org_kde_powerdevil", {
            {"Sleep", "절전"},
            {"Hibernate", "최대 절전"},
            {"PowerOff", "전원 버튼"},
            {"PowerDown", "시스템 종료"},
            {"Turn Off Screen", "화면 끄기"},
            {"Increase Screen Brightness", "화면 밝기 높이기"},
            {"Decrease Screen Brightness", "화면 밝기 낮추기"},
            {"Increase Screen Brightness Small", "화면 밝기 조금 높이기"},
            {"Decrease Screen Brightness Small", "화면 밝기 조금 낮추기"},
            {"Increase Keyboard Brightness", "키보드 밝기 높이기"},
            {"Decrease Keyboard Brightness", "키보드 밝기 낮추기"},
            {"Toggle Keyboard Backlight", "키보드 백라이트 켜기 또는 끄기"},
            {"powerProfile", "전원 모드 전환"},
        }},
        {"KDE Keyboard Layout Switcher", {
            {"Switch to Next Keyboard Layout", "다음 키보드 레이아웃"},
            {"Switch to Last-Used Keyboard Layout", "마지막으로 쓴 키보드 레이아웃"},
        }},
        {"kaccess", {
            {"Toggle Screen Reader On and Off", "화면 읽기 켜기 또는 끄기"},
        }},
        {"org.kde.spectacle.desktop", {
            {"_launch", "Spectacle 열기"},
            {"ActiveWindowScreenShot", "활성 창 스크린샷"},
            {"FullScreenScreenShot", "전체 화면 스크린샷"},
            {"CurrentMonitorScreenShot", "현재 모니터 스크린샷"},
            {"RectangularRegionScreenShot", "영역 스크린샷"},
            {"WindowUnderCursorScreenShot", "커서 아래 창 스크린샷"},
            {"OpenWithoutScreenshot", "캡처하지 않고 열기"},
            {"RecordScreen", "화면 녹화 시작 또는 중지"},
            {"RecordRegion", "영역 녹화"},
            {"RecordWindow", "창 녹화"},
        }},
    };
    return m;
}
const char *ko_name(const std::string &c, const std::string &a) {
    for (auto &[comp, acts] : KO())
        if (c == comp) {
            for (auto &[k, v] : acts) if (a == k) return v;
            return nullptr;
        }
    return nullptr;
}

// component -> group id (the page has the group names); other components are their own group
const std::pair<const char *, const char *> GROUP[] = {
    {"kwin", "kwin"}, {"plasmashell", "plasmashell"}, {"ksmserver", "ksmserver"}, {"kmix", "kmix"},
    {"mediacontrol", "mediacontrol"}, {"org_kde_powerdevil", "power"}, {"kaccess", "access"},
    {"KDE Keyboard Layout Switcher", "kbd"}, {"org.kde.spectacle.desktop", "capture"}};
const char *const ORDER[] = {"delayos", "kwin", "plasmashell", "capture", "kmix", "mediacontrol", "ksmserver", "power",
                             "kbd", "access", "apps"};

// ---------------------------------------------------------------- state

struct Item {
    std::string id, c, a, cn0, n0, n, s, g, gn, x;
    std::vector<int64_t> k, d, kd;
    bool cmd = false;
    int loaded = -1;           // -1: no "loaded" key, 0: False (a command file kglobalaccel has not seen), 1: True
    bool relogin = false;
};
using P = std::shared_ptr<Item>;

// an insertion-ordered id -> item map (a Python dict)
struct Items {
    std::vector<P> v;
    P get(const std::string &id) const {
        for (auto &p : v) if (p->id == id) return p;
        return nullptr;
    }
    void set(const P &it) {
        for (auto &p : v) if (p->id == it->id) { p = it; return; }
        v.push_back(it);
    }
    P pop(const std::string &id) {
        for (size_t i = 0; i < v.size(); i++)
            if (v[i]->id == id) { P p = v[i]; v.erase(v.begin() + i); return p; }
        return nullptr;
    }
};

std::recursive_mutex g_lock;   // one change at a time (the pool has several threads)
Items g_cache;                 // id -> item (with the raw names and the current keys)
struct { int64_t seq = -1; bool on = false; bool hook = false; } g_blk;

bool has(const std::vector<int64_t> &v, int64_t x) {
    for (auto y : v) if (y == x) return true;
    return false;
}

// ---------------------------------------------------------------- D-Bus (busctl)

// One busctl call. false when it failed (None), else the reply's data list ([] for an empty reply).
bool call(const std::string &path, const char *iface, const char *method, const std::vector<std::string> &args, Json &data) {
    std::vector<std::string> argv{"busctl", "--user", "--timeout=5", "--json=short", "--", "call", DEST, path, iface, method};
    argv.insert(argv.end(), args.begin(), args.end());
    Run r = sh(argv, 8);
    data = Json::arr();
    if (r.rc != 0) return false;
    std::string o = strip(r.out);
    if (o.empty()) return true;
    bool ok = false;
    Json j = Json::parse(o, &ok);
    if (!ok || !j.is_obj()) return false;
    const Json &d = j["data"];
    if (d.is_arr()) data = d;
    return true;
}
bool call(const std::string &path, const char *iface, const char *method, const std::vector<std::string> &args = {}) {
    Json d;
    return call(path, iface, method, args, d);
}

std::vector<std::string> aid(const Item &it) { return {"4", it.c, it.a, it.cn0, it.n0}; }

std::vector<std::string> seqs(const std::vector<int64_t> &codes) {
    std::vector<std::string> a{std::to_string(codes.size())};
    for (auto c : codes) { a.push_back("4"); a.push_back(std::to_string(c)); a.push_back("0"); a.push_back("0"); a.push_back("0"); }
    return a;
}

std::vector<std::string> cat(std::vector<std::string> a, const std::vector<std::string> &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// The keys kglobalaccel has for the action now; false when it cannot be asked.
bool live_keys(const Item &it, std::vector<int64_t> &res) {
    Json r;
    if (!call("/kglobalaccel", KGA, "shortcutKeys", cat({"as"}, aid(it)), r) || r.size() == 0) return false;
    res.clear();
    if (!r[size_t{0}].is_arr()) return false;
    for (auto &st : r[size_t{0}].items()) {                  // each (ai) struct is [[k, 0, 0, 0]]
        if (!st.is_arr() || st.size() == 0 || !st[size_t{0}].is_arr() || st[size_t{0}].size() == 0) return false;
        int64_t k = 0;
        if (!pyint(st[size_t{0}][size_t{0}], k)) return false;
        if (k) res.push_back(k);
    }
    return true;
}

void unblock() {
    g_blk.on = false;
    call("/kglobalaccel", KGA, "blockGlobalShortcuts", {"b", "false"});
}

void unblock_at_exit() {
    std::lock_guard<std::recursive_mutex> g(g_lock);
    unblock();
}

// ---------------------------------------------------------------- the DelayOS defaults (/etc/skel)

// KConfig file escapes (\t \n \s \\); "\," stays, the list split below needs it.
std::string unesc(std::string_view v) {
    std::string res;
    size_t i = 0, n = v.size();
    while (i < n) {
        char ch = v[i];
        if (ch == '\\' && i + 1 < n) {
            char nx = v[i + 1];
            i += 2;
            if (nx == 't') res += '\t';
            else if (nx == 'n') res += '\n';
            else if (nx == 'r') res += '\r';
            else if (nx == 's') res += ' ';
            else if (nx == ',') res += "\\,";
            else res += nx;
            continue;
        }
        res += ch;
        i++;
    }
    return res;
}

// First element of a KConfig list ("active,default,name"; a comma inside an element is "\,").
std::string first(std::string_view v) {
    std::string res;
    size_t i = 0, n = v.size();
    while (i < n) {
        char ch = v[i];
        if (ch == '\\' && i + 1 < n) { res += v[i + 1]; i += 2; continue; }
        if (ch == ',') break;
        res += ch;
        i++;
    }
    return res;
}

using Skel = std::map<std::pair<std::string, std::string>, std::vector<std::string>>;

// (component, action) -> key names DelayOS ships as the default.
Skel skel() {
    Skel res;
    std::string text;
    if (!read_file(SKEL, text)) return res;
    std::vector<std::string> groups;
    for (auto &line : text_lines(text)) {
        std::string s = pystrip(line);
        if (s.empty() || s[size_t{0}] == '#') continue;
        if (s[size_t{0}] == '[') {                       // re.findall(r"\[([^\]]*)\]", s)
            groups.clear();
            size_t i = 0;
            while (i < s.size()) {
                if (s[i] == '[') {
                    size_t j = s.find(']', i + 1);
                    if (j == std::string::npos) break;
                    groups.push_back(s.substr(i + 1, j - i - 1));
                    i = j + 1;
                } else {
                    i++;
                }
            }
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos || groups.empty()) continue;
        std::string key = pystrip(std::string_view(line).substr(0, eq));
        std::string val = unesc(std::string_view(line).substr(eq + 1));
        std::string comp, keys;
        if (groups[size_t{0}] == "services") {
            if (groups.size() != 2) continue;
            comp = groups[1];
            keys = replace_all(val, "\\,", ",");
        } else if (groups.size() == 1) {
            comp = groups[0];
            keys = first(val);
        } else {
            continue;
        }
        std::vector<std::string> ks;
        for (auto &k : split(keys, '\t')) if (!k.empty() && k != "none") ks.push_back(k);
        res[{comp, key}] = std::move(ks);
    }
    return res;
}

// Key ints of default names. A modifier alone is taken from the ints kglobalaccel already has for the
// action (`known`); false when that is not possible (the caller keeps kglobalaccel's own default then).
bool resolve(const std::vector<std::string> &nms, const std::vector<int64_t> &known, std::vector<int64_t> &res) {
    res.clear();
    for (auto &nm : nms) {
        bool mod_only = false;
        int64_t c = key_code(nm, &mod_only);
        if (mod_only) {
            bool found = false;
            for (auto k : known) if (key_name(k) == nm) { c = k; found = true; break; }
            if (!found) return false;
        }
        if (c && !has(res, c)) res.push_back(c);
    }
    return true;
}

// ---------------------------------------------------------------- list

std::string cmd_dir() { return data_home() + "/kglobalaccel"; }

// Name and command of one of our command files; false when it is not ours.
bool cmd_entry(const std::string &fname, std::string &name_out, std::string &cmd_out) {
    std::string text;
    if (!read_file(cmd_dir() + "/" + fname, text)) return false;
    if (!valid_utf8(text)) return false;                       // UnicodeDecodeError
    std::string name, cmd;
    bool mine = false;
    for (auto &line : text_lines(text)) {
        if (starts(line, "Name=")) name = line.substr(5);
        else if (starts(line, "Exec=")) cmd = replace_all(line.substr(5), "%%", "%");
        else if (starts(line, "X-DelayOS-Command=")) mine = true;
    }
    if (!mine) return false;
    name_out = name.empty() ? fname : name;
    cmd_out = cmd;
    return true;
}

std::string group_of(const std::string &c) {
    if (starts(c, CMD_PREFIX)) return "custom";
    for (auto &[k, g] : GROUP) if (c == k) return g;
    if (starts(c, "org.delayos.") || starts(c, "delay-")) return "delayos";
    if (ends(c, ".desktop")) return "apps";
    return "c:" + c;
}

Json ints(const std::vector<int64_t> &v) {
    Json j = Json::arr();
    for (auto x : v) j.push(Json(x));
    return j;
}

Json pub(const Item &it) {
    Json j = Json::obj();
    j.set("id", it.id).set("c", it.c).set("a", it.a).set("n", it.n).set("s", it.s).set("g", it.g).set("gn", it.gn);
    j.set("d", ints(it.d)).set("ds", Json::strs(names(it.d))).set("has", !it.k.empty() || !it.d.empty());
    j.set("cmd", it.cmd).set("x", it.x);
    return j;
}

Json state(const Item &it) {
    Json j = Json::obj();
    j.set("id", it.id).set("k", ints(it.k)).set("ks", Json::strs(names(it.k))).set("relogin", it.relogin);
    return j;
}

Json fail_list() {
    return Json::obj({{"ok", false}, {"items", Json::arr()}, {"cur", Json::obj()}, {"groups", Json::arr()}});
}

// ---------------------------------------------------------------- change

std::vector<int64_t> clean(const std::vector<int64_t> &keys) {
    std::vector<int64_t> res;
    for (auto k : keys) if (k > 0 && k <= 0x1FFFFFFF && !has(res, k)) res.push_back(k);
    return res;
}

std::string esc(const std::string &v) { return replace_all(replace_all(v, "\\", "\\\\"), ",", "\\,"); }

// Fallback when kglobalaccel does not answer: the same entry it writes itself, read at the next login.
bool write_rc(const Item &it, const std::vector<int64_t> &keys) {
    std::string cfg = config_home() + "/kglobalshortcutsrc";
    std::string act = join(names(keys), "\t");
    if (act.empty()) act = "none";
    if (ends(it.c, ".desktop")) return kwrite(cfg, std::vector<std::string>{"services", it.c}, it.a, act);
    std::string dfl = join(names(it.kd), "\t");
    if (dfl.empty()) dfl = "none";
    return kwrite(cfg, std::vector<std::string>{it.c}, it.a, esc(act) + "," + esc(dfl) + "," + esc(it.n0));
}

// Make kglobalaccel load a .desktop file it does not have yet (what kcm_keys does for a new entry):
// a dummy action creates the component from the file, then the dummy goes away.
void reg(Item &it) {
    call("/kglobalaccel", KGA, "doRegister", {"as", "4", it.c, "", it.cn0, ""});
    call("/kglobalaccel", KGA, "unregister", {"ss", it.c, ""});
    it.loaded = 1;
}

// Give the action these keys now. True when kglobalaccel has exactly that many keys afterwards
// (it drops a key another action holds); it.relogin when only the file could be written.
bool apply_keys(Item &it, const std::vector<int64_t> &keys) {
    if (it.loaded == 0) reg(it);
    bool r = call("/kglobalaccel", KGA, "setForeignShortcutKeys", cat(cat({"asa(ai)"}, aid(it)), seqs(keys)));
    std::vector<int64_t> got;
    if (!r || !live_keys(it, got)) {
        bool ok = write_rc(it, keys);
        if (ok) { it.k = keys; it.relogin = true; }
        return ok;
    }
    it.k = got;
    it.relogin = false;
    return got.size() == keys.size();
}

std::vector<P> owners(const Item &it, const std::vector<int64_t> &keys) {
    std::vector<P> o;
    for (auto &p : g_cache.v) {
        if (p.get() == &it) continue;
        for (auto k : keys) if (has(p->k, k)) { o.push_back(p); break; }
    }
    return o;
}

} // namespace

Json name_of(int64_t code) {
    return Json::obj({{"k", Json(code)}, {"s", (code > 0 && code <= 0x1FFFFFFF) ? Json(key_name(code)) : Json("")}});
}

Json block(bool on, int64_t seq) {
    std::lock_guard<std::recursive_mutex> g(g_lock);
    if (seq < g_blk.seq) return Json::obj({{"ok", true}, {"on", g_blk.on}});
    g_blk.seq = seq;
    if (on) {
        if (!g_blk.hook) {                       // the app closed while recording: shortcuts must come back
            std::atexit(unblock_at_exit);
            g_blk.hook = true;
        }
        g_blk.on = true;
        call("/kglobalaccel", KGA, "blockGlobalShortcuts", {"b", "true"});
    } else {
        unblock();
    }
    return Json::obj({{"ok", true}, {"on", g_blk.on}});
}

Json list_all() {
    Json comps;
    if (!call("/kglobalaccel", KGA, "allComponents", {}, comps) || comps.size() == 0) return fail_list();
    std::vector<std::string> paths;
    if (comps[size_t{0}].is_arr())
        for (auto &p : comps[size_t{0}].items()) if (p.is_str()) paths.push_back(p.s());
    std::vector<Json> infos(paths.size());
    std::vector<char> got(paths.size(), 0);
    if (!paths.empty()) {
        std::vector<std::function<void()>> calls;
        for (size_t i = 0; i < paths.size(); i++)
            calls.push_back([&, i] { got[i] = call(paths[i], COMP, "allShortcutInfos", {}, infos[i]); });
        parallel(calls);
    }
    bool ko = starts(locale_code(), "ko");
    Skel sk = skel();
    Items items;
    for (size_t i = 0; i < infos.size(); i++) {
        const Json &info = infos[i];
        if (!got[i] || info.size() == 0 || !info[size_t{0}].is_arr()) continue;
        for (auto &row : info[size_t{0}].items()) {
            if (!row.is_arr() || row.size() < 8 || !row[6].is_arr() || !row[7].is_arr()) continue;
            std::string a = pystr(row[size_t{0}]), n0 = pystr(row[1]), c = pystr(row[2]), cn0 = pystr(row[3]);
            std::vector<int64_t> keys, defs;
            bool bad = false;
            for (auto &k : row[6].items()) { int64_t v; if (!pyint(k, v)) { bad = true; break; } if (v) keys.push_back(v); }
            for (auto &k : row[7].items()) { int64_t v; if (!pyint(k, v)) { bad = true; break; } if (v) defs.push_back(v); }
            if (bad || a.empty() || c.empty()) continue;
            bool svc = ends(c, ".desktop");
            bool cmd = starts(c, CMD_PREFIX);
            std::string cn = !cn0.empty() ? cn0 : svc ? c.substr(0, c.size() - 8) : c;
            const char *kn = ko ? ko_name(c, a) : nullptr;
            std::string n;
            if (cmd || (svc && a == "_launch" && !kn)) n = cn;
            else if (svc) n = cn + " · " + (kn ? std::string(kn) : !n0.empty() ? n0 : a);
            else n = kn ? std::string(kn) : !n0.empty() ? n0 : a;
            std::vector<int64_t> d = defs;
            auto sit = sk.find({c, a});
            if (sit != sk.end()) {
                std::vector<int64_t> known = keys, r;
                known.insert(known.end(), defs.begin(), defs.end());
                if (resolve(sit->second, known, r)) d = r;
            }
            auto it = std::make_shared<Item>();
            it->id = c + "|" + a;
            it->c = c; it->a = a; it->cn0 = cn0; it->n0 = n0; it->n = n;
            std::vector<std::string> sp;
            for (auto *x : {&n0, &cn0, &c}) if (!x->empty()) sp.push_back(*x);
            it->s = join(sp, " ");
            it->g = group_of(c);
            it->gn = starts(it->g, "c:") ? cn : "";
            it->k = keys;
            if (!cmd) it->d = d;
            it->kd = defs;
            it->cmd = cmd;
            items.set(it);
        }
    }
    // our command files: the name and command come from the file; one kglobalaccel does not have yet is listed too
    std::vector<std::string> files;
    for (auto &f : list_dir(cmd_dir())) if (cmd_name_ok(f)) files.push_back(f);
    for (auto &f : files) {
        std::string name, cmd;
        if (!cmd_entry(f, name, cmd)) continue;
        P it = items.get(f + "|_launch");
        if (!it) {
            it = std::make_shared<Item>();
            it->id = f + "|_launch"; it->c = f; it->a = "_launch"; it->cn0 = name; it->n0 = name;
            it->g = "custom"; it->cmd = true; it->loaded = 0;
            items.set(it);
        }
        it->n = name; it->x = cmd; it->s = name + " " + cmd;
    }
    for (size_t i = 0; i < items.v.size();) {      // a removed command kglobalaccel still remembers
        auto &it = items.v[i];
        bool in = false;
        for (auto &f : files) if (f == it->c) { in = true; break; }
        if (it->cmd && !in) items.v.erase(items.v.begin() + i);
        else i++;
    }
    {
        std::lock_guard<std::recursive_mutex> g(g_lock);
        g_cache.v = items.v;
    }
    std::vector<P> lst = items.v;
    std::stable_sort(lst.begin(), lst.end(), [](const P &x, const P &y) {
        int kx = x->k.empty() ? 1 : 0, ky = y->k.empty() ? 1 : 0;
        if (kx != ky) return kx < ky;
        return pylower(x->n) < pylower(y->n);
    });
    std::set<std::string> have;
    for (auto &it : lst) have.insert(it->g);
    Json groups = Json::arr();
    for (auto *g : ORDER) if (have.count(g)) groups.push(Json::obj({{"g", g}, {"gn", ""}}));
    std::vector<std::pair<std::string, std::string>> other;     // insertion-ordered g -> gn
    for (auto &it : lst) {
        if (!starts(it->g, "c:")) continue;
        bool found = false;
        for (auto &o : other) if (o.first == it->g) { o.second = it->gn; found = true; break; }
        if (!found) other.emplace_back(it->g, it->gn);
    }
    std::stable_sort(other.begin(), other.end(), [](const auto &x, const auto &y) { return pylower(x.second) < pylower(y.second); });
    for (auto &[g, gn] : other) groups.push(Json::obj({{"g", g}, {"gn", gn}}));
    Json jitems = Json::arr(), cur = Json::obj();
    for (auto &it : lst) jitems.push(pub(*it));
    for (auto &it : lst) cur.set(it->id, state(*it));
    return Json::obj({{"ok", true}, {"items", jitems}, {"cur", cur}, {"groups", groups}});
}

Json set_keys(const std::string &c, const std::string &a, const std::vector<int64_t> &keys0, bool steal) {
    std::lock_guard<std::recursive_mutex> g(g_lock);
    unblock();                                   // recording is over: shortcuts back on before they change
    if (g_cache.v.empty()) list_all();
    P it = g_cache.get(c + "|" + a);
    if (!it) return Json::obj({{"ok", false}, {"changed", Json::arr()}});
    std::vector<int64_t> keys = clean(keys0);
    std::vector<P> os = owners(*it, keys);
    if (!os.empty() && !steal) return Json::obj({{"ok", false}, {"conflict", os[size_t{0}]->n}, {"changed", Json::arr()}});
    Json changed = Json::arr();
    for (auto &o : os) {
        std::vector<int64_t> rest;
        for (auto k : o->k) if (!has(keys, k)) rest.push_back(k);
        apply_keys(*o, rest);
        changed.push(state(*o));
    }
    bool ok = apply_keys(*it, keys);
    changed.push(state(*it));
    return Json::obj({{"ok", ok}, {"relogin", it->relogin}, {"changed", changed}});
}

Json reset_all() {
    std::lock_guard<std::recursive_mutex> g(g_lock);
    unblock();
    if (g_cache.v.empty()) list_all();
    auto same_set = [](const std::vector<int64_t> &x, const std::vector<int64_t> &y) {
        return std::set<int64_t>(x.begin(), x.end()) == std::set<int64_t>(y.begin(), y.end());
    };
    std::vector<P> todo;
    for (auto &it : g_cache.v) if (!it->cmd && !same_set(it->k, it->d)) todo.push_back(it);
    bool ok = true, relogin = false;
    for (auto &it : todo) if (!it->k.empty()) apply_keys(*it, {});
    for (auto &it : todo) {
        std::set<int64_t> taken;
        for (auto &o : g_cache.v) if (o != it) taken.insert(o->k.begin(), o->k.end());
        std::vector<int64_t> want;
        for (auto k : it->d) if (!taken.count(k)) want.push_back(k);   // a default another action holds stays there
        if (!want.empty() || !it->k.empty()) ok = apply_keys(*it, want) && ok;
        relogin = relogin || it->relogin;
    }
    Json changed = Json::arr();
    for (auto &it : todo) changed.push(state(*it));
    return Json::obj({{"ok", ok}, {"n", Json((int64_t)todo.size())}, {"relogin", relogin}, {"changed", changed}});
}

Json add_command(const std::string &name0, const std::string &cmd0) {
    auto nv = u32(join(pysplit(name0), " "));
    std::string name = u8(nv, 0, 80);
    std::string cmd = pystrip(cmd0);
    if (name.empty() || cmd.empty() || contains(cmd, "\n") || contains(cmd, "\r")) return ok(false);
    std::string d = cmd_dir();
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    long long ms = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
    std::string fname = fmt("%s%llx.desktop", CMD_PREFIX, ms);
    std::string body = "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + replace_all(cmd, "%", "%%") +
                       "\nIcon=system-run\nStartupNotify=false\nX-KDE-GlobalAccel-CommandShortcut=true\nX-DelayOS-Command=true\n";
    if (!mkdirs(d) || !write_file(d + "/" + fname, body)) return ok(false);
    auto it = std::make_shared<Item>();
    it->id = fname + "|_launch"; it->c = fname; it->a = "_launch"; it->cn0 = name; it->n0 = name; it->n = name;
    it->s = name + " " + cmd; it->g = "custom"; it->cmd = true; it->x = cmd; it->loaded = 0;
    {
        std::lock_guard<std::recursive_mutex> g(g_lock);
        if (g_cache.v.empty()) list_all();
        g_cache.set(it);
        reg(*it);
    }
    return Json::obj({{"ok", true}, {"item", pub(*it)}, {"changed", Json::arr({state(*it)})}});
}

Json remove_command(const std::string &c) {
    if (!cmd_name_ok(c)) return ok(false);
    {
        std::lock_guard<std::recursive_mutex> g(g_lock);
        unblock();
        P it = g_cache.pop(c + "|_launch");
        if (it && it->loaded != 0) {
            call("/kglobalaccel", KGA, "setForeignShortcutKeys", cat(cat({"asa(ai)"}, aid(*it)), seqs({})));
            call("/kglobalaccel", KGA, "unregister", {"ss", c, "_launch"});
        }
        if (unlink((cmd_dir() + "/" + c).c_str()) != 0 && errno != ENOENT) return ok(false);
    }
    return ok(true);
}

// ---------------------------------------------------------------- CLI / bridge table (Python positional args)

namespace {
std::vector<int64_t> ints_of(const Json &j) {     // _clean's int(k), before its range check
    std::vector<int64_t> o;
    if (!j.is_arr()) return o;
    for (auto &k : j.items()) { int64_t v; if (pyint(k, v)) o.push_back(v); }
    return o;
}
std::string or_empty(const Json &j) { return j.truthy() ? pystr(j) : std::string(); }   // str(x or "")
} // namespace

SB_FN("keys.name_of", [](const Json &a) -> Json {
    int64_t code = 0;
    if (!pyint(a[size_t{0}], code)) return Json::obj({{"k", 0}, {"s", ""}});
    return name_of(code);
});
SB_FN("keys.list_all", [](const Json &) -> Json { return list_all(); });
SB_FN("keys.block", [](const Json &a) -> Json {
    int64_t seq = 0;
    if (a.size() > 1 && !pyint(a[1], seq)) seq = 0;
    return block(a[size_t{0}].truthy(), seq);
});
SB_FN("keys.set_keys", [](const Json &a) -> Json { return set_keys(pystr(a[size_t{0}]), pystr(a[1]), ints_of(a[2]), a[3].truthy()); });
SB_FN("keys.reset_all", [](const Json &) -> Json { return reset_all(); });
SB_FN("keys.add_command", [](const Json &a) -> Json { return add_command(or_empty(a[size_t{0}]), or_empty(a[1])); });
SB_FN("keys.remove_command", [](const Json &a) -> Json { return remove_command(pystr(a[size_t{0}])); });

} // namespace ds::settings::sb::keys
