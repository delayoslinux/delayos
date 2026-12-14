// 하는 일: S3 모듈(전원, 알림, 트레이, 미디어, 세션)이 같이 쓰는 작은 도구예요.
//          Theme.qml 의 색 토큰, 팝업 바탕(단색 + 테두리 + Delay Light 가장자리), 선 아이콘 그리기,
//          여러 줄 글자 나누기, 짧은 움직임 계산, 명령 출력 비동기 읽기, D-Bus 속성 읽기 도우미.
// 부르는 곳: src/power, src/notify, src/tray, src/media, src/session 의 모든 .cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <libintl.h>
#include <systemd/sd-bus.h>
#include "gfx/canvas.h"
#include "gfx/text.h"
#include "ui/theme.h"

namespace ds::s3 {
// a translation with a context (msgctxt): the modules share one catalogue, and "Desktop" is 바탕 화면 (the folder)
// elsewhere but 데스크톱 (virtual desktops) in the Control Center. key = "ctx\004English"; English when untranslated.
inline const char *tr_ctx(const char *key, const char *en) {
    const char *t = dgettext("delay-shell-native", key);
    return t == key ? en : t;
}

// ---- Theme.qml tokens that ui/theme.h does not carry yet (same values, dark / light)
inline Color text1() { return theme::get().dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F); }
inline Color text2() { return theme::get().dark ? Color::rgb(0xC2C2C8) : Color::rgb(0x5E5E66); }
inline Color text3() { return theme::get().dark ? Color::rgb(0x8E8E95) : Color::rgb(0x85858C); }
inline Color hover() { return theme::get().dark ? Color::white(.05f) : Color::black(.045f); }
inline Color hover_strong() { return theme::get().dark ? Color::white(.08f) : Color::black(.07f); }
inline Color pressed() { return theme::get().dark ? Color::white(.11f) : Color::black(.10f); }
inline Color divider() { return theme::get().dark ? Color::white(.06f) : Color::black(.08f); }
inline Color button_bg() { return theme::get().dark ? Color::white(.08f) : Color::black(.06f); }
inline Color rim() { return theme::get().dark ? Color::white(.05f) : Color::black(.06f); }
inline Color glass_dark() { return theme::get().dark ? Color::rgb(0x202024) : Color::rgb(0xF3F3F5); }
inline Color glass_tile() { return theme::get().dark ? Color::white(.06f) : Color::white(.70f); }
Color text_on_accent();          // white or near-black, whichever reads better on the accent (WCAG)
Color accent_text();             // accent lightened on dark surfaces
Color mix(Color a, Color b, float t);   // a→b

// ---- drawing
// popup/menu/banner surface: solid tint, 1 px rim, Delay Light edge along the top
void surface_bg(Canvas &c, float w, float h, float radius, Color tint, Color rim_c, bool light_edge = true);
void surface_bg_at(Canvas &c, const Rect &b, float radius, Color tint, Color rim_c, bool light_edge = true);   // inside another surface
// glyphs.js line icon centred in box r (size logical px). Returns false when the name is unknown.
bool glyph(Canvas &c, std::string_view name, const Rect &r, float size, Color col, float stroke = 1.5f);
// glyph with its top-left at x,y
bool glyph_at(Canvas &c, std::string_view name, float x, float y, float size, Color col, float stroke = 1.5f);
// themed or file icon centred in r; false when not found
bool icon(Canvas &c, std::string_view name, const Rect &r, float size, float alpha = 1.f);
// vertical centre of a one-line text in a box
inline float baseline_mid(const TextLayout &t, float top, float h) { return top + (h - t.height()) / 2 + t.ascent(); }

// split UTF-8 text into at most max_lines lines no wider than width (word wrap, then character
// wrap for long words and CJK); the last line is elided with "…". Lines are rebuilt only when asked.
void wrap(std::vector<TextLayout> &out, std::string_view text, float size, Weight w, float scale, float width, int max_lines);

// ---- motion: a 0..1 progress that starts now and lasts ms (0 ms = already done)
struct Anim {
    uint64_t t0 = 0;
    int ms = 0;
    void start(int dur);
    float t() const;              // linear 0..1
    bool running() const { return ms > 0 && t() < 1.f; }
};
float ease_out_back(float t, float overshoot = 1.70158f);

// ---- processes: run argv detached and hand its stdout (up to 64 KiB) to cb when it exits.
// Never blocks: the pipe is watched by the loop.
void read_cmd(const std::vector<std::string> &argv, std::function<void(int status, std::string out)> cb);

// ---- D-Bus helpers (async only)
using Reply = std::function<void(sd_bus_message *m)>;   // m = nullptr on error
// method call with a pre-built message filler; reply handler optional
void call(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *member,
          const std::function<void(sd_bus_message *)> &fill, Reply on_reply = {});
// Properties.Get; the reply is positioned inside the variant
void get_prop(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *prop, Reply r);
// Properties.GetAll; calls each(name, m) with m positioned at the variant of every entry
void get_all(sd_bus *bus, const char *dest, const char *path, const char *iface,
             std::function<void(const char *name, sd_bus_message *m)> each, std::function<void(bool ok)> done = {});
void set_prop_b(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *prop, bool v);
// iterate a{sv} the message is positioned at (enters and exits the array)
void each_dict(sd_bus_message *m, const std::function<void(const char *key, sd_bus_message *m)> &fn);
// read the variant the message is positioned at, if it has the given type; skip otherwise
bool var_bool(sd_bus_message *m, bool &out);
bool var_u32(sd_bus_message *m, uint32_t &out);
bool var_i32(sd_bus_message *m, int32_t &out);
bool var_double(sd_bus_message *m, double &out);
bool var_str(sd_bus_message *m, std::string &out);      // s or o
bool var_strv(sd_bus_message *m, std::vector<std::string> &out);   // as or ao
// PropertiesChanged on (sender, path prefix, iface): fn(path, m positioned at the a{sv})
void on_props(sd_bus *bus, const char *sender, const char *path, const char *iface,
              std::function<void(const char *path, sd_bus_message *m)> fn);

// kdeglobals [KDE Action Restrictions] key (true = allowed)
bool authorized(const char *action);

} // namespace ds::s3

namespace ds::s3 {
// Where popups of the bar's right end sit (CC, calendar, tray menus): margins from the output's bottom and right
// edges, used with exclusive zone -1. split (default): above the floating system group; taskbar: above the bar.
struct BarEdge { bool split; int bottom; int right; };
BarEdge bar_edge();
}
namespace ds::s3 {
float out_lw();   // logical size of the first output (1920 / 1080 until known)
float out_lh();
}
namespace ds::s3 {
// TH-17: pointing hand over a clickable control, arrow elsewhere (callers call it when the hovered control changes)
void hand_cursor(bool on);
}
namespace ds::s3 {
// G24: which tray button opened the Control Center (only that one is highlighted), and whether it opens at the
// notification list (the bell). Set by tray/status.cpp before it opens the panel; read by power/controlcenter.cpp.
void cc_set_opener(const void *who, bool notes);
const void *cc_opener();
bool cc_take_notes_first();     // true once after the bell opened it
const void *cc_notes_opener();  // opener token of Win+N (delay-shell query controlcenter notifications): only the bell lit
}
