// 하는 일: 게임 컨트롤(C++). Android 게임 위에 키 배치(칩)를 보여 주는 투명한 전체 화면 레이어와 편집 모드
//          (Win+Shift+G), 그리고 키·마우스를 터치로 바꾸는 입력 도우미(delay-gamecontrols-input, gcinput.c)를 이어요.
//          Python 판(qml/GameControls.qml + androidback.py + gcinput.py)과 같은 파일·같은 동작이에요.
// 부르는 곳: /usr/bin/delay-gamecontrols 가 이 파일이 있으면 바로 실행해요(DELAY_APPS_PY=1 이면 Python 판).
//            delay-game-key(Win+G·F12 → --toggle), Win+Shift+G(--edit), 설정 > 키 매핑의 '편집', androidctl 자동 켜기.
//
// The overlay is a layer surface over everything: clicks and keys go through it to the game (empty input region,
// no keyboard) except while editing, so KWin never has to give the focus back. A small KWin script only reports
// the active window (keys become touches only while an Android window is in front).
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "core/proc.h"
#include "gfx/glyphs.h"
#include "gfx/text.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <glob.h>
#include <map>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

using namespace ds;
using namespace ds::ui;
using sk::Json;

namespace {
const char *APP_ID = "org.delayos.GameControls";
const char *HELPER = "/usr/lib/delayos/delay-gamecontrols-input";
const char *SCRIPT = "delay-gamecontrols-native";   // not the Python one's name: KWin keeps a loaded name's text

std::string gc_file() { return sk::config_home() + "/delayos/gamecontrols.json"; }
std::string layout_dir() { return sk::config_home() + "/delayos/gamecontrols"; }

// ---- files (androidback.settings / load_layout / save_layout) -------------------------------------------------
Json read_json(const std::string &path, bool *ok) {
    std::string s;
    *ok = false;
    if (!sk::read_file(path, s)) return Json();
    Json j = Json::parse(s, ok);
    return j;
}
Json settings() {
    bool ok;
    Json j = read_json(gc_file(), &ok);
    if (ok && j.is_obj()) return j;
    return Json::obj({{"enabled", true}, {"autoOn", true}, {"showKeys", true}, {"aimSpeed", 0.45}, {"games", Json::arr()}});
}
Json load_layout(const std::string &pkg) {
    bool ok;
    for (const std::string &p : {layout_dir() + "/" + pkg + ".json", "/usr/share/delayos/gamecontrols/" + pkg + ".json"}) {
        Json j = read_json(p, &ok);
        if (ok && j.is_obj()) return j;
    }
    return Json::obj({{"package", pkg}, {"controls", Json::arr()}});
}
// whole file or nothing (tmp + rename): Settings > 키 매핑 and androidctl read it meanwhile
void save_layout(const std::string &pkg, Json layout, const std::string &name) {
    sk::mkdirs(layout_dir());
    layout.set("package", pkg);
    sk::write_file(layout_dir() + "/" + pkg + ".json", layout.dump() + "\n");
    Json s = settings();
    Json games = Json::arr();
    for (auto &g : s["games"].items()) if (g["package"].str() != pkg) games.push(g);
    games.push(Json::obj({{"package", pkg}, {"name", name.empty() ? pkg : name}, {"layout", "사용자 배치"}}));
    s.set("games", games);
    sk::write_file(gc_file(), s.dump() + "\n");
}

// ---- key names (stored by the editor) -> evdev codes, US positions (gcinput.py _KEYS) -------------------------
const char *JAMO = "ㅂㅈㄷㄱㅅㅛㅕㅑㅐㅔㅁㄴㅇㄹㅎㅗㅓㅏㅣㅋㅌㅊㅍㅠㅜㅡㅃㅉㄸㄲㅆㅒㅖ";
const char *JAMO_KEYS = "QWERTYUIOPASDFGHJKLZXCVBNMQWERTOP";
// the jamo of JAMO as separate UTF-8 strings (each 3 bytes)
std::vector<std::string> jamo_list() {
    std::vector<std::string> v;
    for (const char *p = JAMO; *p; p += 3) v.emplace_back(p, 3);
    return v;
}
const std::map<std::string, int> &keymap() {
    static std::map<std::string, int> m = [] {
        std::map<std::string, int> k = {{"SPACE", 57}, {"SHIFT", 42}, {"CTRL", 29}, {"TAB", 15}, {"CLICK", 0x110},
                                        {"RIGHT CLICK", 0x111}, {"MIDDLE", 0x112}, {"WHEEL UP", 0x1000},
                                        {"WHEEL DOWN", 0x1001}, {"F11", 87}, {"F12", 88}};
        auto row = [&k](const char *s, int first) { for (int i = 0; s[i]; i++) k[std::string(1, s[i])] = first + i; };
        row("QWERTYUIOP", 16); row("ASDFGHJKL", 30); row("ZXCVBNM", 44); row("1234567890", 2); row("!@#$%^&*()", 2);
        for (int i = 0; i < 10; i++) k["F" + std::to_string(i + 1)] = 59 + i;
        const char *sym = "-_=+[{]};:'\"`~\\|,<.>/?";
        const int codes[] = {12, 12, 13, 13, 26, 26, 27, 27, 39, 39, 40, 40, 41, 41, 43, 43, 51, 51, 52, 52, 53, 53};
        for (int i = 0; sym[i]; i++) k[std::string(1, sym[i])] = codes[i];
        auto j = jamo_list();
        for (size_t i = 0; i < j.size(); i++) k[j[i]] = k[std::string(1, JAMO_KEYS[i])];
        return k;
    }();
    return m;
}
std::string upper_ascii(std::string s) {
    for (char &c : s) if (c >= 'a' && c <= 'z') c = char(c - 32);
    return s;
}
int code(const std::string &name) {
    auto &m = keymap();
    auto it = m.find(upper_ascii(sk::strip(name)));
    return it == m.end() ? 0 : it->second;
}

struct Area { float x, y, w, h; };
// layout (normalised to the game area) -> helper lines in screen px; any = something to map
std::vector<std::string> commands(const Json &layout, Area a, double speed, bool &any) {
    std::vector<std::string> out = {"clear"};
    bool has_aim = false;
    char b[160];
    for (auto &c : layout["controls"].items()) {
        if (!c["x"].is_num() || !c["y"].is_num()) continue;
        long x = lround(a.x + c["x"].d() * a.w), y = lround(a.y + c["y"].d() * a.h);
        long r = lround(c["r"].d(0) * a.h);
        std::string t = c["type"].str();
        if (t == "joystick") {
            int k[4] = {0, 0, 0, 0};
            auto &keys = c["keys"];
            if (keys.size() < 4) continue;
            for (int i = 0; i < 4; i++) k[i] = code(keys[i].str());
            if (!(k[0] || k[1] || k[2] || k[3])) continue;
            snprintf(b, sizeof b, "stick %d %d %d %d %ld %ld %ld", k[0], k[1], k[2], k[3], x, y, std::max(r, 8L));
            out.push_back(b);
        } else if (t == "aim") {
            has_aim = true;
            snprintf(b, sizeof b, "aim %ld %ld %ld", x, y, std::max(r, 8L));
            out.push_back(b);
        } else if ((t == "tap" || t == "repeat" || t == "swipe") && code(c["key"].str())) {
            snprintf(b, sizeof b, "%s %d %ld %ld", t.c_str(), code(c["key"].str()), x, y);
            out.push_back(b);
        }
    }
    snprintf(b, sizeof b, "speed %.3f", speed);
    out.push_back(b);
    out.push_back(has_aim ? "capture 1" : "capture 0");
    any = out.size() > 3;
    return out;
}

// ---- the input helper (root through pkexec; lives as long as its stdin, i.e. this process) ---------------------
struct Helper {
    pid_t pid = -1;
    int in = -1, out = -1, watch = -1;
    std::string buf, screen;
    bool failed = false, mapped = false, game = false;

    void apply(const Json &layout, const Json &cfg, Area a, int sw, int sh, const std::string &scr, bool editing) {
        bool on = !(cfg["enabled"].type() == Json::Bool && !cfg["enabled"].b()) && !editing;
        double sp = cfg["aimSpeed"].is_num() ? cfg["aimSpeed"].d() : 0.45;
        double speed = 0.25 + 2.0 * std::min(1.0, std::max(0.0, sp));
        bool any = false;
        auto lines = commands(on ? layout : Json::obj(), a, speed, any);
        mapped = any;
        if (!any && pid < 0) return;                  // nothing to send: no root helper for an empty layout
        screen = scr;
        std::vector<std::string> all = {"screen " + std::to_string(sw) + " " + std::to_string(sh)};
        all.insert(all.end(), lines.begin(), lines.end());
        all.push_back(game && any ? "active 1" : "active 0");
        send(all);
    }
    void set_active(bool g) {
        game = g;
        send({g && mapped ? "active 1" : "active 0"});
    }
    void send(const std::vector<std::string> &lines) {
        if (pid < 0) {
            if (failed || !mapped || access(HELPER, X_OK) != 0) return;
            if (!start()) { failed = true; return; }
        }
        std::string s;
        for (auto &l : lines) { s += l; s += '\n'; }
        const char *p = s.data();
        size_t n = s.size();
        while (n) {
            ssize_t w = write(in, p, n);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) { failed = true; close_in(); return; }   // refused or gone: keep drawing, no new prompt
            p += w; n -= size_t(w);
        }
    }
    bool start() {
        int a[2], b[2];
        if (pipe2(a, O_CLOEXEC) < 0) return false;
        if (pipe2(b, O_CLOEXEC) < 0) { close(a[0]); close(a[1]); return false; }
        pid_t p = fork();
        if (p < 0) { close(a[0]); close(a[1]); close(b[0]); close(b[1]); return false; }
        if (p == 0) {
            dup2(a[0], 0); dup2(b[1], 1);
            int nul = open("/dev/null", O_WRONLY);
            if (nul >= 0) dup2(nul, 2);
            signal(SIGPIPE, SIG_DFL);
            execlp("pkexec", "pkexec", HELPER, (char *)nullptr);
            _exit(127);
        }
        close(a[0]); close(b[1]);
        pid = p; in = a[1]; out = b[0];
        fcntl(out, F_SETFL, fcntl(out, F_GETFL) | O_NONBLOCK);
        watch = Loop::get().watch(out, EPOLLIN, [this](uint32_t) { read_out(); });
        return true;
    }
    void read_out() {
        char tmp[512];
        for (;;) {
            ssize_t n = read(out, tmp, sizeof tmp);
            if (n > 0) { buf.append(tmp, size_t(n)); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
            ended();                                  // EOF: the helper is gone
            return;
        }
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string line = sk::strip(buf.substr(0, nl));
            buf.erase(0, nl + 1);
            // the touchscreen belongs to the screen the overlay covers (KWin maps it to one output)
            if (sk::starts(line, "touch ") && !screen.empty())
                proc::spawn({"busctl", "--user", "set-property", "org.kde.KWin", "/org/kde/KWin/InputDevice/" + line.substr(6),
                             "org.kde.KWin.InputDevice", "outputName", "s", screen}, {});
        }
    }
    void close_in() { if (in >= 0) { close(in); in = -1; } }
    void ended() {
        if (watch >= 0) { Loop::get().unwatch(watch); watch = -1; }
        if (out >= 0) { close(out); out = -1; }
        close_in();
        int st = 0;
        if (pid > 0 && waitpid(pid, &st, 0) == pid)
            failed = !(WIFEXITED(st) && WEXITSTATUS(st) == 0);   // 126/127: pkexec refused
        pid = -1;
    }
    // quitting: EOF on its stdin releases every grab and lifts every touch
    void stop() {
        close_in();
        if (pid > 0) {
            for (int i = 0; i < 20; i++) {
                if (waitpid(pid, nullptr, WNOHANG) == pid) { pid = -1; break; }
                usleep(50000);
            }
        }
    }
};

// ---- is Android (still) running: `waydroid session start` of this user (androidctl.session_pid) ---------------
bool is_session(pid_t pid) {
    std::string s;
    if (!sk::read_file("/proc/" + std::to_string(pid) + "/cmdline", s)) return false;
    auto a = sk::split(s, '\0');
    return a.size() > 3 && sk::ends(a[1], "waydroid") && a[2] == "session" && a[3] == "start";
}
pid_t session_pid() {
    uid_t me = getuid();
    for (auto &d : sk::list_dir("/proc")) {
        if (d.empty() || d[0] < '0' || d[0] > '9') continue;
        struct stat st;
        if (stat(("/proc/" + d).c_str(), &st) != 0 || st.st_uid != me) continue;
        std::string s;
        if (!sk::read_file("/proc/" + d + "/cmdline", s)) continue;
        auto a = sk::split(s, '\0');
        if (a.size() > 3 && (sk::ends(a[0], "python3") || sk::ends(a[0], "python")) && sk::ends(a[1], "waydroid") &&
            a[2] == "session" && a[3] == "start")
            return pid_t(atoi(d.c_str()));
    }
    return 0;
}

// ---- drawing helpers --------------------------------------------------------------------------------------------
const Color GLASS = Color::rgb(0x202024), RIM = Color::white(.05f), TEXT1 = Color::rgb(0xF7F7F8);
Color accent() { return theme::get().accent; }

struct Txt {
    TextLayout lay;
    void set(Canvas &c, const std::string &s, float size, Weight w) {
        if (!lay.same(s, size, w, c.scale())) lay.set(s, size, w, c.scale());
    }
    float width() const { return lay.width(); }
    // centred vertically in [y, y + h)
    void draw(Canvas &c, float x, float y, float h, Color col) { c.text(lay, x, y + (h - lay.height()) / 2 + lay.ascent(), col); }
};
void pill(Canvas &c, const Rect &r, float radius) {
    c.round(r, radius, GLASS);
    c.border(r, radius, 1, RIM);
}
void crosshair(Canvas &c, float cx, float cy, float size, Color col) {
    float r = size * .32f, s = 1.4f;
    // ring of 24 segments + four ticks (the theme's crosshairs icon)
    std::vector<Pt> ring;
    for (int i = 0; i <= 24; i++) ring.push_back({cx + r * std::cos(i * float(M_PI) / 12), cy + r * std::sin(i * float(M_PI) / 12)});
    c.stroke(ring, s, col, Cap::Round);
    float a = size / 2;
    c.stroke({{cx, cy - a}, {cx, cy - r * .45f}}, s, col, Cap::Round);
    c.stroke({{cx, cy + r * .45f}, {cx, cy + a}}, s, col, Cap::Round);
    c.stroke({{cx - a, cy}, {cx - r * .45f, cy}}, s, col, Cap::Round);
    c.stroke({{cx + r * .45f, cy}, {cx + a, cy}}, s, col, Cap::Round);
}

struct Tool { const char *id; const char *glyph; std::string text; };
std::vector<Tool> &tools() {
    static std::vector<Tool> t = {
        {"tap", "cursor", sk::tr("탭")}, {"joystick", "gamepad", sk::tr("조이스틱")}, {"aim", "", sk::tr("마우스 조준")},
        {"repeat", "refresh", sk::tr("반복")}, {"swipe", "swap", sk::tr("스와이프")}, {"remove", "trash", sk::tr("제거")}};
    return t;
}

// ---- the overlay -------------------------------------------------------------------------------------------------
class View;
struct GC {
    std::string pkg = "com.dts.freefiremax";
    bool editing = false, started = false, explicit_pkg = false;
    Json cfg = Json::obj({{"enabled", true}, {"showKeys", true}});
    Json layout = Json::obj({{"controls", Json::arr()}});
    Json backup;
    bool has_backup = false;
    std::string tool;            // tap | joystick | aim | repeat | swipe | remove
    int pending = -1;            // the chip waiting for a key
    Window *win = nullptr;
    View *view = nullptr;
    Output *out = nullptr;
    Helper helper;
    sd_bus_slot *obj = nullptr;
    // the game's window still there (androidback.overlay_alive)
    pid_t spid = 0;
    bool game_seen = false, alive_busy = false;
    int no_game = 0;
    // toast
    float toast_op = 0;
    int toast_timer = -1;
    long toast_t0 = 0;

    float sw() const { return out && out->lw > 0 ? float(out->lw) : 1280.f; }
    float sh() const { return out && out->lh > 0 ? float(out->lh) : 800.f; }
    // the game area: the screen minus the 28 px top bar (layouts are normalised to it, as in the Python version)
    Area area() const { return {0, 28, sw(), sh() - 28}; }
    bool off() const { return cfg["enabled"].type() == Json::Bool && !cfg["enabled"].b() && !editing; }
    Json &controls() { if (!layout["controls"].is_arr()) layout.set("controls", Json::arr()); return *layout.find("controls"); }

    void handle(const std::vector<std::string> &a);
    void reload();
    void push();
    void set_editing(bool on);
    void save();
    void cancel();
    void place(float x, float y);
    void set_key(const std::string &name);
    void remove_at(int i);
    bool no_android = false;     // started with Android not running: the toast says so, then the overlay quits
    void show_toast();
    void toast_tick();
    void alive();
    void setup_kwin();
    void redraw();
};
GC g;

class View : public Widget {
public:
    Txt title_t, hint_t, toast_t, chip_t, small_t;
    std::vector<Txt> tool_t{6}, btn_t{2};
    int hot = -1;                 // toolbar item under the pointer: 0..5 tools, 6 cancel, 7 save
    int drag = -1;                // chip being moved
    float dx = 0, dy = 0, px = 0, py = 0;
    bool moved = false, press_bg = false;

    // toolbar geometry: items laid out in paint, kept for hit tests
    Rect bar_r{}, items[8]{};

    Pt pos(const Json &c) const {
        Area a = g.area();
        return {a.x + float(c["x"].d()) * a.w, a.y + float(c["y"].d()) * a.h};
    }
    bool ring(const Json &c) const { auto t = c["type"].str(); return t == "joystick" || t == "aim"; }
    std::string label(const Json &c) const {
        std::string k = c["key"].str();
        return k.empty() ? "?" : k == "Right click" ? sk::tr("오른쪽 클릭") : k == "Click" ? sk::tr("클릭") : k;
    }
    int chip_at(float x, float y) {
        auto &cs = g.controls().items();
        for (int i = int(cs.size()) - 1; i >= 0; i--) {
            Pt p = pos(cs[size_t(i)]);
            float h = ring(cs[size_t(i)]) ? 24 : 21;
            if (std::fabs(x - p.x) <= h && std::fabs(y - p.y) <= h) return i;
        }
        return -1;
    }
    int item_at(float x, float y) const {
        if (!g.editing) return -1;
        for (int i = 0; i < 8; i++) if (items[i].contains(x, y)) return i;
        return -1;
    }

    void paint(Canvas &c, const Rect &) override {
        if (g.editing) {
            // Cover the whole display. Saved controls still use the game's coordinates.
            Rect r{0, 0, rect.w, rect.h};
            c.fill(r, Color::black(.12f));
            c.border(r, 0, 1, accent());
        }
        bool show = g.cfg["showKeys"].type() != Json::Bool || g.cfg["showKeys"].b();
        if ((show && !g.off() && !g.no_android) || g.editing) paint_chips(c);   // no game to put them on: the notice only
        if (g.editing) { paint_bar(c); paint_hint(c); }
        if (g.toast_op > 0) paint_toast(c);
    }
    void paint_chips(Canvas &c) {
        auto &cs = g.controls().items();
        for (size_t i = 0; i < cs.size(); i++) {
            const Json &ch = cs[i];
            Pt p = pos(ch);
            if (int(i) == drag && moved) p = {px - dx, py - dy};
            if (ring(ch)) {
                float rr = float(ch["r"].d(0)) * g.area().h;
                Rect rc{p.x - rr, p.y - rr, rr * 2, rr * 2};
                c.round(rc, rr, Color::black(.12f));
                c.border(rc, rr, 1, Color::white(.55f));
                if (ch["type"].str() == "joystick") {
                    static const int off[4][2] = {{0, -1}, {-1, 0}, {0, 1}, {1, 0}};
                    for (size_t k = 0; k < 4 && k < ch["keys"].size(); k++) {
                        Rect sq{p.x + off[k][0] * rr - 10, p.y + off[k][1] * rr - 10, 20, 20};
                        c.round(sq, 4, Color::black(.6f));
                        c.border(sq, 4, 1, Color::white(.35f));
                        small_t.set(c, ch["keys"][k].str(), 10, Weight::SemiBold);
                        small_t.draw(c, sq.x + (20 - small_t.width()) / 2, sq.y, 20, Color::white(1));
                    }
                } else {
                    small_t.set(c, sk::tr("마우스 조준"), 11, Weight::Normal);
                    float h = 14 + small_t.lay.height();
                    crosshair(c, p.x, p.y - h / 2 + 7, 14, Color::white(1));
                    small_t.draw(c, p.x - small_t.width() / 2, p.y - h / 2 + 14, small_t.lay.height(), Color::white(1));
                }
                continue;
            }
            std::string l = label(ch);
            chip_t.set(c, l, 13, Weight::SemiBold);
            bool pillshape = utf8_len(l) > 2;   // QML: label.length > 2
            float w = pillshape ? chip_t.width() + 22 : 42, h = pillshape ? 32 : 42;
            Rect r{p.x - w / 2, p.y - h / 2, w, h};
            c.round(r, h / 2, Color::black(.45f));
            bool wait = g.pending == int(i);
            c.border(r, h / 2, wait ? 2 : 1, wait ? accent() : Color::white(.35f));
            chip_t.draw(c, r.x + (w - chip_t.width()) / 2, r.y, h, Color::white(1));
            if (ch["type"].str() == "repeat") draw_glyph(c, "refresh", r.x + w - 5, r.y + 5, 10, accent());
        }
    }
    static size_t utf8_len(const std::string &s) {
        size_t n = 0;
        for (unsigned char ch : s) if ((ch & 0xC0) != 0x80) n++;
        return n;
    }
    void paint_bar(Canvas &c) {
        // contents: title, |, six tools, |, 취소, 저장 (spacing 4) in a 39 px pill at least 930 wide
        title_t.set(c, sk::tr("게임 컨트롤"), 13, Weight::SemiBold);
        float w = title_t.width() + 10 + 4 + 1 + 4;
        auto &ts = tools();
        for (size_t i = 0; i < ts.size(); i++) {
            tool_t[i].set(c, ts[i].text, 13, Weight::Normal);
            w += 14 + 6 + tool_t[i].width() + 20 + 4;
        }
        w += 1 + 4;
        btn_t[0].set(c, sk::tr("취소"), 13, Weight::Normal);
        btn_t[1].set(c, sk::tr("저장"), 13, Weight::SemiBold);
        w += btn_t[0].width() + 28 + 4 + btn_t[1].width() + 28;
        float bw = std::min(rect.w, std::max(930.f, w + 24));
        bar_r = {std::round((rect.w - bw) / 2), 10, bw, 39};
        pill(c, bar_r, 10);
        float x = std::round(bar_r.x + (bw - w) / 2), y = bar_r.y, h = 39;
        title_t.draw(c, x, y, h, TEXT1);
        x += title_t.width() + 10 + 4;
        c.fill({x, y + 9.5f, 1, 20}, RIM);
        x += 1 + 4;
        for (size_t i = 0; i < ts.size(); i++) {
            float iw = 14 + 6 + tool_t[i].width() + 20;
            Rect r{x, y + 5, iw, 29};
            items[i] = r;
            bool sel = g.tool == ts[i].id;
            if (sel || hot == int(i)) c.round(r, 7, Color::white(sel ? .14f : .07f));
            if (*ts[i].glyph) draw_glyph(c, ts[i].glyph, r.x + 10 + 7, r.y + 14.5f, 14, TEXT1);
            else crosshair(c, r.x + 10 + 7, r.y + 14.5f, 14, TEXT1);
            tool_t[i].draw(c, r.x + 10 + 14 + 6, r.y, 29, TEXT1);
            x += iw + 4;
        }
        c.fill({x, y + 9.5f, 1, 20}, RIM);
        x += 1 + 4;
        for (int k = 0; k < 2; k++) {
            Rect r{x, y + 5, btn_t[k].width() + 28, 29};
            items[6 + k] = r;
            Color bg = k == 0 ? Color::black(.5f) : accent();
            c.round(r, 7, bg);
            if (hot == 6 + k) c.round(r, 7, Color::white(.08f));
            btn_t[k].draw(c, r.x + 14, r.y, 29, k == 0 ? TEXT1 : theme::get().textOnAccent());
            x += r.w + 4;
        }
    }
    void paint_hint(Canvas &c) {
        if (g.pending < 0 && g.tool.empty()) return;
        std::string s = g.pending >= 0 ? sk::tr("키를 누르거나 마우스 버튼을 클릭하거나 휠을 돌리세요. Esc를 누르면 취소됩니다.")
                      : g.tool == "remove" ? sk::tr("지울 버튼을 클릭하세요.") : sk::tr("게임에서 버튼을 둘 곳을 클릭하세요.");
        hint_t.set(c, s, 13, Weight::Normal);
        float w = hint_t.width() + 32;
        Rect r{std::round((rect.w - w) / 2), rect.h - 112, w, 33};     // clear of the floating dock (it sat 3 px over its top)
        pill(c, r, 16.5f);
        hint_t.draw(c, r.x + 16, r.y, 33, TEXT1);
    }
    void paint_toast(Canvas &c) {
        std::string s = g.no_android ? sk::tr("Android가 실행 중이 아닙니다. Android 게임을 먼저 여세요.")
                      : g.off() ? sk::tr("게임 컨트롤이 꺼져 있습니다. 설정 > 키 매핑에서 켤 수 있습니다.")
                                : sk::tr("게임 컨트롤 켜짐. Alt는 마우스를 풀고, F12는 끄고, Win+Shift+G는 편집합니다.");
        toast_t.set(c, s, 13, Weight::Normal);
        float w = std::max(528.f, toast_t.width() + 60);
        Rect r{std::round((rect.w - w) / 2), 38, w, 33};
        float op = std::min(1.f, std::max(0.f, g.toast_op));
        c.round(r, 16.5f, GLASS.with_alpha(op));
        c.border(r, 16.5f, 1, RIM.with_alpha(op));
        float cw = 16 + 8 + toast_t.width(), x = r.x + (w - cw) / 2;
        draw_glyph(c, "gamepad", x + 8, r.y + 16.5f, 16, TEXT1.with_alpha(op));
        toast_t.draw(c, x + 24, r.y, 33, TEXT1.with_alpha(op));
    }

    // ---- input (only while editing: otherwise the surface takes none)
    bool on_press(float x, float y, int b) override {
        if (!g.editing) return false;
        px = x; py = y; moved = false; press_bg = false; drag = -1;
        int it = item_at(x, y);
        if (it >= 0) {
            if (b != 0x110) return true;
            if (it < 6) { g.tool = g.tool == tools()[size_t(it)].id ? "" : tools()[size_t(it)].id; g.redraw(); }
            else if (it == 6) g.cancel();
            else g.save();
            return true;
        }
        if (bar_r.contains(x, y)) return true;
        if (g.pending >= 0) {
            g.set_key(b == 0x111 ? "Right click" : b == 0x112 ? "Middle" : "Click");
            return true;
        }
        int ch = chip_at(x, y);
        if (ch >= 0 && b == 0x110) {
            if (g.tool == "remove") { g.remove_at(ch); return true; }
            Pt p = pos(g.controls().items()[size_t(ch)]);
            drag = ch; dx = x - p.x; dy = y - p.y;
            return true;
        }
        press_bg = true;
        return true;
    }
    void on_drag(float x, float y) override {
        if (drag < 0) return;
        if (!moved && std::fabs(x - px) + std::fabs(y - py) < 2) return;
        moved = true; px = x; py = y;
        update();
    }
    void on_release(float x, float y, int b) override {
        if (drag >= 0) {
            if (moved) {
                Area a = g.area();
                Json &c = g.controls().items()[size_t(drag)];
                c.set("x", (double(x) - dx - a.x) / double(a.w));
                c.set("y", (double(y) - dy - a.y) / double(a.h));
                g.push();
            }
            drag = -1; moved = false;
            update();
            return;
        }
        (void)b;   // QML onClicked takes all three buttons
        if (press_bg && !g.tool.empty() && g.tool != "remove") g.place(x, y);
        press_bg = false;
    }
    void on_move(float x, float y) override {
        int h = item_at(x, y);
        if (h != hot) { hot = h; update(); }
    }
    bool on_scroll(float, float dy) override {
        if (!g.editing || g.pending < 0 || dy == 0) return false;
        g.set_key(dy < 0 ? "Wheel up" : "Wheel down");
        return true;
    }
    uint32_t cursor_shape() const override { return hot >= 0 ? 4 : 1; }
};

// ---- GC ------------------------------------------------------------------------------------------------------------
void GC::redraw() { if (view) view->update(); }

void GC::handle(const std::vector<std::string> &a) {
    bool edit = std::find(a.begin(), a.end(), "--edit") != a.end();
    bool toggle = std::find(a.begin(), a.end(), "--toggle") != a.end();
    // a second --toggle while running turns it off (the second start only hands its arguments over)
    if (!edit && toggle && started) { app::quit(); return; }
    for (auto &s : a) {
        if (s.empty() || s[0] == '-') continue;
        explicit_pkg = true;
        if (s != pkg) { pkg = s; if (started) reload(); }
        break;
    }
    if (edit) { backup = layout; has_backup = true; set_editing(true); }
    started = true;
}

void GC::reload() {
    Json l = load_layout(pkg);
    if (!l["controls"].is_arr()) return;
    layout = l;
    if (editing) { backup = layout; has_backup = true; }
    push();
    redraw();
}

void GC::push() {
    if (!started) return;
    helper.apply(layout, cfg, area(), int(sw()), int(sh()), out ? out->name : "", editing);
}

void GC::set_editing(bool on) {
    if (editing == on) return;
    editing = on;
    if (win) {
        win->set_input_passthrough(!on);
        win->set_keyboard(on ? LayerSpec::KbExclusive : LayerSpec::KbNone);
        win->set_shortcuts_inhibit(on);     // KWin's own Alt+F4 / Meta keys reach the editor (M17)
    }
    if (!on) { tool.clear(); pending = -1; }
    push();
    redraw();
}

void GC::save() {
    set_editing(false);
    std::string name = layout["name"].str();
    save_layout(pkg, layout, name.empty() ? pkg : name);
    show_toast();
}

void GC::cancel() {
    if (has_backup) layout = backup;
    set_editing(false);
}

void GC::place(float x, float y) {
    Area a = area();
    Json c = Json::obj({{"type", tool}, {"x", (double(x) - a.x) / double(a.w)}, {"y", (double(y) - a.y) / double(a.h)}, {"key", ""}});
    if (tool == "joystick") { c.set("r", 0.125); c.set("keys", Json::strs({"W", "A", "S", "D"})); }
    if (tool == "aim") { c.set("r", 0.225); c.set("key", "Mouse"); }
    controls().push(c);
    if (tool == "tap" || tool == "repeat" || tool == "swipe") pending = int(controls().size()) - 1;
    push();
    redraw();
}

void GC::set_key(const std::string &name) {
    if (pending < 0 || pending >= int(controls().size())) return;
    controls().items()[size_t(pending)].set("key", name);
    pending = -1;
    push();
    redraw();
}

void GC::remove_at(int i) {
    auto &v = controls().items();
    if (i < 0 || i >= int(v.size())) return;
    v.erase(v.begin() + i);
    if (pending == i) pending = -1;
    else if (pending > i) pending--;
    push();
    redraw();
}

long now_ms() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return long(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}
// fade in 220 ms (OutBack), hold 3 s, fade out 220 ms; switched off: quit after it
void GC::show_toast() {
    toast_t0 = now_ms();
    if (toast_timer < 0) toast_tick();
}
void GC::toast_tick() {
    toast_timer = -1;
    long t = now_ms() - toast_t0;
    int in = theme::get().ms(220), outd = theme::get().ms(220);
    if (t < in) {
        float u = float(t) / float(in) - 1;   // OutBack: overshoots a little (opacity is clamped when drawn)
        const float s = 1.70158f;
        toast_op = u * u * ((s + 1) * u + s) + 1;
    } else if (t < in + 3000) {
        toast_op = 1;
    } else if (t < in + 3000 + outd) {
        toast_op = 1 - float(t - in - 3000) / float(std::max(outd, 1));
    } else {
        toast_op = 0;
        redraw();
        if (off() || no_android) app::quit();
        return;
    }
    redraw();
    toast_timer = Loop::get().after(t >= in && t < in + 3000 ? int(in + 3000 - t) : 16, [] { g.toast_tick(); });
}

// The game's window gone for 2 checks after it was seen, or never seen within 90 s, or Android stopped: quit
// (60-90 MB that nothing else frees). While editing it waits until the edit ends.
void GC::alive() {
    Loop::get().after(3000, [] { g.alive(); });
    if (!(spid && is_session(spid))) spid = session_pid();
    if (!spid) { if (!editing && !no_android) app::quit(); return; }     // no_android: the toast quits when it ends
    sd_bus *b = bus::session();
    if (!b || alive_busy) return;
    alive_busy = true;
    std::string q = "waydroid." + pkg;
    int r = sd_bus_call_method_async(b, nullptr, "org.kde.KWin", "/WindowsRunner", "org.kde.krunner1", "Match",
        [](sd_bus_message *m, void *, sd_bus_error *) -> int {
            g.alive_busy = false;
            if (sd_bus_message_is_method_error(m, nullptr)) return 0;      // KWin cannot be asked: keep the overlay
            int n = 0;
            if (sd_bus_message_enter_container(m, 'a', "(sssida{sv})") > 0) {
                while (sd_bus_message_skip(m, "(sssida{sv})") > 0) n++;
                sd_bus_message_exit_container(m);
            }
            if (n > 0) { g.game_seen = true; g.no_game = 0; return 0; }
            g.no_game++;
            if (!g.editing && (g.game_seen ? g.no_game >= 2 : g.no_game >= 30)) app::quit();
            return 0;
        }, nullptr, "s", q.c_str());
    if (r < 0) alive_busy = false;
}

// KWin tells us the active window: keys become touches only while an Android game is in front; its package
// becomes the layout when none was named, and the settings are read again (Settings > 키 매핑 may have changed them)
int on_active(sd_bus_message *m, void *, sd_bus_error *) {
    const char *cls = "";
    sd_bus_message_read(m, "s", &cls);
    std::string c = cls ? cls : "";
    std::string low = c;
    for (char &ch : low) ch = char(tolower((unsigned char)ch));
    g.helper.set_active(sk::starts(low, "waydroid"));
    std::string p = sk::starts(c, "waydroid.") ? c.substr(9) : "";
    if (!p.empty() && !g.explicit_pkg && !g.editing && p != g.pkg) { g.pkg = p; g.reload(); }
    Json s = settings();
    if (!(s == g.cfg)) { g.cfg = s; g.push(); g.redraw(); }
    return sd_bus_reply_method_return(m, "");
}

void GC::setup_kwin() {
    sd_bus *b = bus::session();
    if (!b) return;
    static const sd_bus_vtable vt[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("active", "s", "", on_active, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    if (sd_bus_add_object_vtable(b, &obj, "/gc", APP_ID, vt, nullptr) < 0) return;
    sd_bus_request_name_async(b, nullptr, APP_ID, 0, nullptr, nullptr);
    std::string js =
        "function rep(w) {\n"
        "    callDBus(\"org.delayos.GameControls\", \"/gc\", \"org.delayos.GameControls\", \"active\", w ? \"\" + w.resourceClass : \"\");\n"
        "}\n"
        "workspace.windowActivated.connect(rep);\n"
        "rep(workspace.activeWindow);\n";
    bus::kwin_script(SCRIPT, js, [](bool) {});
}

class OverlayWin : public Window {
public:
    explicit OverlayWin(Output *o) : Window("delay-gamecontrols", FullScreenOverlay, false) {
        spec_.output = o;
        spec_.ns = "delayos-gamecontrols";
        bg = Color{0, 0, 0, 0};
        on_key = [](const KeyEvent &e) {
            if (!e.pressed || !g.editing) return false;
            // an overlay layer gets no close request from KWin: Alt+F4 here is the editor's Cancel
            if (e.alt && e.sym == XKB_KEY_F4) { g.pending = -1; g.cancel(); return true; }
            if (e.sym == XKB_KEY_Escape) {
                if (g.pending >= 0) g.remove_at(g.pending);
                else g.cancel();
                return true;
            }
            std::string n = key_name(e);
            if (!n.empty()) { g.set_key(n); return true; }
            return false;
        };
        on_close = [] { return false; };
    }
    // GameControls.qml keyName: a few keys by name, otherwise the key's text upper-cased; a Hangul jamo becomes the
    // English key at its place (what reaches the game is the key's position). Keys without text (Alt, arrows) give "".
    static std::string key_name(const KeyEvent &e) {
        switch (e.sym) {
        case XKB_KEY_space: return "Space";
        case XKB_KEY_Shift_L: case XKB_KEY_Shift_R: return "Shift";
        case XKB_KEY_Control_L: case XKB_KEY_Control_R: return "Ctrl";
        case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: return "Tab";
        default: break;
        }
        if (e.sym >= XKB_KEY_F1 && e.sym <= XKB_KEY_F12) return "F" + std::to_string(e.sym - XKB_KEY_F1 + 1);
        std::string t = e.utf8;
        if (t.empty() || (unsigned char)t[0] < 0x20 || t[0] == 0x7f) return "";
        t = upper_ascii(t);
        auto j = jamo_list();
        for (size_t i = 0; i < j.size(); i++) if (t == j[i]) return std::string(1, JAMO_KEYS[i]);
        return t;
    }
};
} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (sk::instance::forward(APP_ID, args)) return 0;
    signal(SIGPIPE, SIG_IGN);                 // the helper's pipe: a closed end is an error, not a signal
    if (!app::init(argc, argv, nullptr)) return 1;
    app::quit_on_last_window = false;
    sk::instance::listen(APP_ID, [](std::vector<std::string> a, std::string) { g.handle(a); });

    auto &outs = Wl::get().outputs;
    g.out = outs.empty() ? nullptr : outs[0];
    auto *w = new OverlayWin(g.out);
    g.win = w;
    g.view = new View();
    w->set_root(g.view);
    w->set_input_passthrough(true);           // clicks and keys go through to the game
    w->show();

    g.setup_kwin();
    g.handle(args);
    g.cfg = settings();
    if (!g.editing && !session_pid()) g.no_android = true;     // say why nothing happens, instead of quitting silently
    if (g.no_android)          // the on-screen notice lasts seconds: also leave it in the notification history
        sk::detach({"notify-send", "-a", sk::tr("게임 컨트롤"), "-i", "input-gaming", sk::tr("게임 컨트롤"),
                    sk::tr("Android가 실행 중이 아닙니다. Android 게임을 먼저 여세요.")});
    if (!g.editing) g.show_toast();
    g.reload();                               // also hands the layout to the helper
    Loop::get().after(3000, [] { g.alive(); });

    int rc = app::run();
    sk::instance::release();
    g.helper.stop();
    bus::kwin_script_unload(SCRIPT);
    if (sd_bus *b = bus::session()) sd_bus_flush(b);
    return rc;
}
