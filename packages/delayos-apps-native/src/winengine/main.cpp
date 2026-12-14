// 하는 일: 딜레이엔진(Windows 프로그램 실행기)의 C++ 판 delay-winengine-native 예요. 파이썬 판(winengine/engine.py,
//          runtimes.py, qml/main.qml·settings.qml·fallback.qml)과 똑같이 동작해요:
//   delay-winengine FILE            delay-open 을 DELAY_ENGINE_UI=1 로 띄우고, 앱 창이 뜰 때까지 작은 "여는 중" 창
//   delay-winengine --settings      프로그램별 실행 방식(자동/Proton/Wine, 잊기) — ~/.config/delayos/engine-apps.conf
//   delay-winengine --fallback FILE "Wine 으로 다시 시도할까요?" 답을 stdout 에 (wine-always | wine-once | cancel)
//   --mac FILE / .dmg .pkg .mpkg    delay-macapps 로 넘겨요. --force: 안티치트 확인을 건너뛰어요.
// 부르는 곳: /usr/bin/delay-winengine (설치돼 있으면 여기로 exec; DELAY_APPS_PY=1 이면 파이썬 판), delay-open.
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "core/proc.h"
#include "gfx/image.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fnmatch.h>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;

namespace {

bool winvm_present();
std::string winvm_dir();

// ---------------------------------------------------------------- names (engine.py product_name / _tidy)
bool ieq_at(const std::string &s, size_t i, const char *w) {
    size_t n = strlen(w);
    if (s.size() - i != n) return false;
    for (size_t k = 0; k < n; k++)
        if (tolower((unsigned char)s[i + k]) != w[k]) return false;
    return true;
}
// does s[i..] (to the end) match (setup|install(er)?|x64|x86|win(64|32)?|v?\d+(\.\d+)+) ?
bool tail_word(const std::string &s, size_t i) {
    for (const char *w : {"setup", "install", "installer", "x64", "x86", "win", "win64", "win32"})
        if (ieq_at(s, i, w)) return true;
    if (i < s.size() && (s[i] == 'v' || s[i] == 'V')) i++;
    size_t d = i;
    while (d < s.size() && isdigit((unsigned char)s[d])) d++;
    if (d == i) return false;
    int groups = 0;
    while (d < s.size()) {
        if (s[d] != '.') return false;
        size_t e = ++d;
        while (d < s.size() && isdigit((unsigned char)s[d])) d++;
        if (d == e) return false;
        groups++;
    }
    return groups > 0;
}
std::string tidy(const std::string &path) {
    std::string base = sk::basename(path);
    size_t dot = base.rfind('.');
    if (dot != std::string::npos && dot > 0) base.resize(dot);
    std::string b = base;
    for (size_t i = 0; i < base.size(); i++) {
        bool sep = base[i] == '-' || base[i] == '_' || base[i] == '.';
        if ((sep && tail_word(base, i + 1)) || tail_word(base, i)) { b = base.substr(0, i); break; }
    }
    if (b.empty()) b = base;
    for (char &c : b)
        if (c == '_' || c == '-') c = ' ';
    b = sk::strip(b);
    return b.empty() ? base : b;
}

void put_utf8(std::string &o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
}
bool printable(uint32_t c) { return !(c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x2028 || c == 0x2029 || (c >= 0xD800 && c < 0xE000)); }

// ProductName / FileDescription of the PE version resource (UTF-16LE, in the last 4 MB), else the tidy name
std::string product_name(const std::string &path) {
    std::string low = sk::lower(path);
    if (sk::ends(low, ".exe") || sk::ends(low, ".dll")) {
        struct stat st;
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size < 600LL * 1024 * 1024) {
            off_t from = std::max<off_t>(0, st.st_size - 4 * 1024 * 1024);
            std::string tail(size_t(st.st_size - from), '\0');
            ssize_t got = pread(fd, tail.data(), tail.size(), from);
            tail.resize(got > 0 ? size_t(got) : 0);
            close(fd); fd = -1;
            for (const char *key : {"ProductName", "FileDescription"}) {
                std::string k;
                for (const char *p = key; ; p++) { k += *p; k += '\0'; if (!*p) break; }
                size_t i = tail.rfind(k);
                if (i == std::string::npos) continue;
                size_t j = i + k.size();
                while (j + 1 < tail.size() && tail[j] == 0 && tail[j + 1] == 0) j += 2;
                size_t end = tail.find(std::string("\0\0", 2), j);
                while (end != std::string::npos && end > 0 && (end - j) % 2) end = tail.find(std::string("\0\0", 2), end + 1);
                if (end == std::string::npos) continue;
                std::string s;
                size_t n = 0;
                bool ok = true;
                for (size_t q = j; q + 1 < end + 1 && q + 1 <= end; q += 2) {
                    uint32_t c = uint8_t(tail[q]) | uint8_t(tail[q + 1]) << 8;
                    if (c >= 0xD800 && c < 0xDC00 && q + 3 < end) {
                        uint32_t c2 = uint8_t(tail[q + 2]) | uint8_t(tail[q + 3]) << 8;
                        if (c2 >= 0xDC00 && c2 < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); q += 2; }
                    }
                    if (c >= 0xD800 && c < 0xE000) continue;   // "ignore" a lone surrogate
                    put_utf8(s, c);
                    n++;
                    if (!printable(c) && !(c == ' ')) ok = false;
                }
                // Python .strip() then 1 < len < 60 and isprintable()
                std::string t = sk::strip(s);
                size_t cps = 0;
                for (unsigned char ch : t) cps += (ch & 0xC0) != 0x80;
                (void)n;
                if (ok && cps > 1 && cps < 60) return t;
            }
        }
        if (fd >= 0) close(fd);
    }
    return tidy(path);
}

// all descendant pids of pid (/proc ppid walk)
std::set<int> children(int pid) {
    std::map<int, std::vector<int>> kids;
    for (auto &d : sk::list_dir("/proc")) {
        if (d.empty() || !isdigit((unsigned char)d[0])) continue;
        std::string st = sk::read_file("/proc/" + d + "/stat");
        size_t rp = st.rfind(')');
        if (rp == std::string::npos) continue;
        int ppid = 0;
        if (sscanf(st.c_str() + rp + 1, " %*c %d", &ppid) == 1) kids[ppid].push_back(atoi(d.c_str()));
    }
    std::set<int> res;
    std::vector<int> todo{pid};
    while (!todo.empty()) {
        int p = todo.back(); todo.pop_back();
        auto it = kids.find(p);
        if (it == kids.end()) continue;
        for (int c : it->second)
            if (res.insert(c).second) todo.push_back(c);
    }
    return res;
}

std::string abspath(const std::string &p) {
    std::string a = p;
    if (a.empty() || a[0] != '/') { char b[4096]; a = std::string(getcwd(b, sizeof b) ? b : "/") + "/" + a; }
    // normalise "." / ".." / "//" as os.path.abspath
    std::vector<std::string> out;
    for (auto &part : sk::split(a, '/', true)) {
        if (part == ".") continue;
        if (part == "..") { if (!out.empty()) out.pop_back(); continue; }
        out.push_back(part);
    }
    return "/" + sk::join(out, "/");
}

// ---------------------------------------------------------------- the tinted icon tile (40×40, rSm, SIcon tint)
class Tile : public Widget {
public:
    std::string name;     // theme icon (mask) or line glyph
    Color tint{};
    Tile() { fixed_w = fixed_h = 40; }
    void paint(Canvas &c, const Rect &) override {
        auto &t = theme::get();
        float o = op();
        c.round(rect, theme::T::rSm, (t.dark ? Color::rgb(0x1C1F27) : Color::rgb(0xE9EAEE)).with_alpha(o));
        c.border(rect, theme::T::rSm, 1, Color::white(.06f).with_alpha(o));
        int px = int(std::lround(20 * c.scale()));
        // dialog-warning is a colour icon (the "!" is part of it): drawn as is, as the QML SIcon shows it
        if (name == "dialog-warning" && icon::get(name, px)) { draw_icon(c, name, {rect.x + 10, rect.y + 10, 20, 20}); return; }
        pixman_image_t *m = glyph_only() ? nullptr : icon::get(name, px);
        if (m) c.mask(m, int(std::lround((rect.x + 10) * c.scale())), int(std::lround((rect.y + 10) * c.scale())), tint.with_alpha(o));
        else draw_glyph(c, name, rect.x + 20, rect.y + 20, 20, tint.with_alpha(o));
    }
private:
    bool glyph_only() const { return name == "cross"; }
};

std::string T_title() { return sk::tr("딜레이엔진"); }

// ---------------------------------------------------------------- open: the "여는 중" dialog (main.qml + engine.py)
struct Engine {
    std::string path, name, anticheat, state = "starting", message;
    bool slow = false, shown = false, script = false;
    int pid = 0, alive_timer = -1;
    std::string svc;
    sd_bus_slot *obj = nullptr;
    Window *w = nullptr;
    Tile *tile = nullptr;
    Label *title = nullptr, *sub = nullptr;
    ProgressBar *bar = nullptr;
    Box *err_row = nullptr, *block_row = nullptr;
    Button *vm_btn = nullptr;

    void refresh() {
        bool err = state == "error", blk = state == "blocked";
        int h = blk ? 156 : 122;
        w->set_size(400, h);
        w->set_min_size(400, h);
        w->set_max_size(400, h);   // fixed size (main.qml min = max): no maximise button
        tile->name = err ? "cross" : blk ? "dialog-warning" : "window-duplicate";
        tile->tint = err ? Color::rgb(0xE5484D) : blk ? Color::rgb(0xE6A817) : theme::get().accent;
        tile->update();
        title->set_text(err ? sk::replace_all(sk::tr("%1을(를) 열 수 없습니다"), "%1", name)
                        : blk ? sk::tr("DelayOS에서 실행되지 않는 게임입니다")
                              : sk::replace_all(sk::tr("%1 여는 중..."), "%1", name));
        sub->set_text(err || blk ? message : slow ? sk::tr("처음 한 번은 시간이 걸릴 수 있습니다.") : name);
        sub->max_lines = blk ? 3 : 2;
        bar->set_visible(!err && !blk);
        err_row->set_visible(err);
        // Wine could not run it either: the Windows VM can (a file of the home folder, which the VM sees). Never for a
        // game that anti-cheat blocks (blk): the VM is not a way around it.
        vm_btn->set_visible(err && winvm_present() && sk::starts(path, sk::home() + "/"));
        block_row->set_visible(blk);
        if ((err || blk) && !shown) show();
        w->request_layout();
    }
    void show() { shown = true; w->show(); }

    void set_state(const std::string &s) { state = s; refresh(); }

    void start() {
        if (!anticheat.empty()) { message = anticheat; set_state("blocked"); return; }
        launch();
    }
    void run_anyway() { anticheat.clear(); launch(); }

    // startDetached: the program outlives us (double fork); the pid of delay-open comes back over a pipe
    int start_detached() {
        int pp[2], ep[2];
        if (pipe2(pp, O_CLOEXEC) < 0) return -1;
        if (pipe2(ep, O_CLOEXEC) < 0) { close(pp[0]); close(pp[1]); return -1; }
        std::string dir = sk::dirname(path);
        pid_t a = fork();
        if (a < 0) { close(pp[0]); close(pp[1]); close(ep[0]); close(ep[1]); return -1; }
        if (a == 0) {
            setsid();
            pid_t b = fork();
            if (b == 0) {
                sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, nullptr);
                if (chdir(dir.c_str()) < 0) { /* as QProcess: run where we are */ }
                setenv("DELAY_ENGINE_UI", "1", 1);
                const char *argv[] = {"delay-open", path.c_str(), nullptr};
                execvp(argv[0], (char *const *)argv);
                int e = errno;
                if (write(ep[1], &e, sizeof e) < 0) {}
                _exit(127);
            }
            int v = b;
            if (write(pp[1], &v, sizeof v) < 0) {}
            _exit(0);
        }
        close(pp[1]); close(ep[1]);
        int st;
        waitpid(a, &st, 0);
        int child = -1, e = 0;
        if (read(pp[0], &child, sizeof child) != sizeof child) child = -1;
        if (child > 0 && read(ep[0], &e, sizeof e) == sizeof e) child = -1;   // exec failed
        close(pp[0]); close(ep[0]);
        return child;
    }

    void launch() {
        // delay-open first, the window watch after (engine.py: the program starts that much sooner)
        int p = start_detached();
        if (p <= 0) { message = sk::tr("딜레이엔진을 시작하지 못했습니다."); set_state("error"); return; }
        pid = p;
        watch_windows();
        set_state("waiting");
        tick_alive();
        Loop::get().after(12000, [this] { if (state == "waiting") { slow = true; refresh(); } });
        Loop::get().after(180000, [this] { finish(); });
    }
    void tick_alive() {
        alive_timer = Loop::get().after(1000, [this] {
            alive_timer = -1;
            if (state != "waiting") return;
            if (!sk::exists("/proc/" + std::to_string(pid)) && children(pid).empty()) {
                message = sk::tr("이 프로그램을 시작하지 못했습니다. Windows 호환성 설정을 확인하세요.");
                unload();
                set_state("error");
                return;
            }
            tick_alive();
        });
    }

    // ---- D-Bus + KWin: the script reports every new window (no polling)
    static int on_window(sd_bus_message *m, void *ud, sd_bus_error *) {
        auto *e = static_cast<Engine *>(ud);
        const char *p = "", *rc = "", *cap = "";
        sd_bus_message_read(m, "sss", &p, &rc, &cap);
        e->window_added(atoi(p), rc ? rc : "", cap ? cap : "");
        return sd_bus_reply_method_return(m, "");
    }
    void window_added(int wpid, const std::string &rclass, const std::string &caption) {
        if (getenv("DELAY_ENGINE_DEBUG")) fprintf(stderr, "windowAdded %d %s %s %s\n", wpid, rclass.c_str(), caption.c_str(), state.c_str());
        if (state == "done" || state == "error" || !pid || wpid == getpid()) return;
        std::string rc = sk::lower(rclass);
        if (sk::starts(rc, "wineboot") || sk::starts(rc, "winetricks") || sk::starts(rc, "zenity") || sk::strip(caption) == "Wine") return;
        // Wine's and Proton's own helper processes (desktop/tray, services, the steam.exe stub) are not the program:
        // taking them as "it started" closed this window before a program that then failed could say so
        static const char *sys_exe[] = {"explorer.exe", "services.exe", "winedevice.exe", "plugplay.exe", "svchost.exe",
                                        "rpcss.exe", "conhost.exe", "start.exe", "steam.exe", "tabtip.exe", "winemenubuilder.exe",
                                        "xalia.exe", "umu.exe", "control.exe"};   // Proton: accessibility helper, launcher stub; Wine Mono setup
        for (const char *s : sys_exe) if (rc == s) return;
        // our own windows (the "Try with Wine?" question is a child of delay-open): not the program
        if (sk::starts(rc, "org.delayos.")) return;
        // the Windows process behind the window: Wine names it after the .exe (argv[0] "C:\...\good.exe"); Proton's
        // windows carry "steam_app_*" / "steam_proton" and the Wayland driver none, so the class alone missed them
        std::string exe;
        if (wpid > 0) {
            std::string cl;
            if (sk::read_file("/proc/" + std::to_string(wpid) + "/cmdline", cl)) {
                cl = cl.substr(0, cl.find('\0'));
                size_t s = cl.find_last_of("\\/");
                exe = sk::lower(s == std::string::npos ? cl : cl.substr(s + 1));
            }
        }
        for (const char *s : sys_exe) if (exe == s) return;
        bool mine = wpid && (wpid == pid || children(pid).count(wpid));
        bool wineish = sk::ends(rc, ".exe") || sk::contains(rc, "wine") || sk::starts(rc, "steam_app") ||
                       sk::starts(rc, "steam_proton") || sk::ends(exe, ".exe");
        if (getenv("DELAY_ENGINE_DEBUG")) fprintf(stderr, "  exe=%s mine=%d wineish=%d\n", exe.c_str(), int(mine), int(wineish));
        if (mine || wineish) finish();
    }
    void watch_windows() {
        sd_bus *bus = bus::session();
        if (!bus) { fprintf(stderr, "delay-winengine: window watch unavailable: no session bus\n"); return; }
        static const sd_bus_vtable vt[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_METHOD("windowAdded", "sss", "", on_window, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_VTABLE_END};
        svc = "org.delayos.WinEngine.p" + std::to_string(getpid());
        if (sd_bus_add_object_vtable(bus, &obj, "/", "org.delayos.WinEngine", vt, this) < 0) return;
        sd_bus_request_name_async(bus, nullptr, svc.c_str(), 0, nullptr, nullptr);
        std::string title = T_title();
        std::string esc;
        for (char c : title) { if (c == '"' || c == '\\') esc += '\\'; esc += c; }
        std::string js =
            "function place(w) {\n"
            "    if ((\"\" + w.caption).indexOf(\"" + esc + "\") === 0 && w.pid === " + std::to_string(getpid()) + ") {\n"
            "        var b = workspace.clientArea(KWin.PlacementArea, w);\n"
            "        w.frameGeometry = { x: b.x + (b.width - w.frameGeometry.width) / 2, y: b.y + (b.height - w.frameGeometry.height) / 2,\n"
            "                            width: w.frameGeometry.width, height: w.frameGeometry.height };\n"
            "    }\n"
            "}\n"
            "function report(w) {\n"
            "    place(w);\n"
            "    callDBus(\"" + svc + "\", \"/\", \"org.delayos.WinEngine\", \"windowAdded\", \"\" + (w.pid || 0), \"\" + w.resourceClass, \"\" + w.caption);\n"
            "}\n"
            "workspace.windowAdded.connect(report);\n";
        script = true;
        bus::kwin_script("delay-winengine-" + std::to_string(getpid()), js);
    }
    void unload() {
        if (script) { bus::kwin_script_unload("delay-winengine-" + std::to_string(getpid())); script = false; }
    }

    void finish() {
        if (state == "done") return;
        state = "done";
        unload();
        quit();
    }
    void cancel() {
        unload();
        if (pid && state == "waiting") {
            auto kids = children(pid);
            for (auto it = kids.rbegin(); it != kids.rend(); ++it) ::kill(*it, SIGTERM);
            ::kill(pid, SIGTERM);
        }
        state = "done";
        quit();
    }
    void quit() {
        // the unload call is async: give the bus one turn to send it
        Loop::get().after(30, [] { app::quit(0); });
    }
};

int run_open(const std::string &path, const std::string &anticheat) {
    static Engine e;
    e.path = abspath(path);
    e.name = tidy(e.path);
    e.anticheat = anticheat;
    // the name from the .exe in the background while the window is built (engine.py: _read_name thread)
    sk::work::run([p = e.path, out = &e] { std::string n = product_name(p); Loop::get().defer([out, n] {
        if (n != out->name) { out->name = n; if (out->w) out->refresh(); } }); }, [] {});
    auto *w = new Window(T_title(), "org.delayos.WinEngine", 400, 122);
    e.w = w;
    w->set_min_size(400, 122);
    w->set_max_size(400, 122);
    auto *root = column(0);
    root->pad[0] = 16; root->pad[1] = 20; root->pad[2] = 16; root->pad[3] = 20;
    auto *top = root->add<Box>(Box::Row, 16);
    e.tile = top->add<Tile>();
    e.tile->valign = Align::Start;
    auto *col = top->add<Box>(Box::Column, 2);
    col->stretch = 1;
    e.title = col->add<Label>("", 16, Weight::SemiBold);
    e.sub = col->add<Label>("", 12);
    e.sub->tone = Tone::Secondary;
    e.sub->wrap = true;
    col->add<Spacer>(6, 0);
    e.bar = col->add<ProgressBar>();
    e.bar->indeterminate = true;
    e.bar->thickness = 3;
    e.bar->fixed_h = 3;
    e.bar->fixed_w = 285;
    e.bar->halign = Align::Start;
    root->add<Spacer>(0, 1);
    e.err_row = root->add<Box>(Box::Row, 8);
    e.err_row->halign = Align::End;
    e.err_row->add<Button>(sk::tr("설정"), [] { proc::detach({"delay-settings", "appsupport#windows"}); e.quit(); });
    e.vm_btn = e.err_row->add<Button>(sk::tr("Windows VM에서 열기"), [] { proc::detach({"/usr/lib/delayos/delay-winvm", "open", e.path}); e.quit(); });
    auto *c1 = e.err_row->add<Button>(sk::tr("닫기"), [] { e.quit(); });
    c1->variant = Button::Accent;
    e.block_row = root->add<Box>(Box::Row, 8);
    e.block_row->halign = Align::End;
    e.block_row->add<Button>(sk::tr("그래도 실행"), [] { e.run_anyway(); });
    auto *c2 = e.block_row->add<Button>(sk::tr("닫기"), [] { e.quit(); });
    c2->variant = Button::Accent;
    w->set_root(root);
    w->on_close = [] { e.cancel(); return true; };
    e.refresh();
    // shown at 0.8 s only while it is still waiting (or failed); a fast app never sees the dialog
    Loop::get().after(800, [] { if (!e.shown && (e.state == "waiting" || e.state == "error")) e.show(); });
    e.start();
    return app::run();
}

// ---------------------------------------------------------------- engine-apps.conf (runtimes.py)
std::string conf_path() { return sk::config_home() + "/delayos/engine-apps.conf"; }
const char *HEADER = "# Delay Engine: runtime per Windows program (KEY=auto|proton|wine|vm; auto = Proton first). See delay-open.\n";
bool valid(const std::string &v) { return v == "auto" || v == "proton" || v == "wine" || v == "vm"; }

std::vector<std::pair<std::string, std::string>> conf_read() {
    std::vector<std::pair<std::string, std::string>> res;
    std::string s;
    if (!sk::read_file(conf_path(), s)) return res;
    for (auto &raw : sk::split(s, '\n')) {
        std::string line = raw;
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty() || line[0] == '#' || line.find('=') == std::string::npos) continue;
        size_t eq = line.rfind('=');
        std::string k = line.substr(0, eq), v = sk::lower(sk::strip(line.substr(eq + 1)));
        if (k.empty() || !valid(v)) continue;
        std::string kl = sk::lower(k);
        res.erase(std::remove_if(res.begin(), res.end(), [&](auto &e) { return sk::lower(e.first) == kl; }), res.end());
        res.emplace_back(k, v);
    }
    return res;
}
bool conf_write(const std::vector<std::pair<std::string, std::string>> &entries) {
    std::string p = conf_path();
    sk::mkdirs(sk::dirname(p));
    std::string out = HEADER;
    for (auto &[k, v] : entries)
        if (k.find('\n') == std::string::npos) out += k + "=" + v + "\n";
    std::string tmp = p + "." + std::to_string(getpid());
    FILE *f = fopen(tmp.c_str(), "w");
    if (!f) return false;
    bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp.c_str(), p.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}
std::string file_of(const std::string &key) {
    if (key.size() < 3 || sk::lower(key.substr(0, 3)) != "c:/") return "";
    std::string base = sk::data_home() + "/delay/windows";
    base = sk::home() + "/.local/share/delay/windows";   // runtimes.py: always ~/.local/share
    for (const std::string &b : {base, base + "-wine"}) {
        std::string p = b + "/drive_c/" + key.substr(3);
        if (sk::is_file(p)) return p;
    }
    return "";
}
bool proton_present() {
    return sk::is_file("/usr/share/steam/compatibilitytools.d/proton-delayos/proton") || sk::have("umu-run");
}

// ---------------------------------------------------------------- Windows VM (delay-winvm, docs/ko/winvm.md)
std::string winvm_dir() { return sk::data_home() + "/delay/winvm"; }
bool winvm_present() { return sk::is_file(winvm_dir() + "/disk.qcow2") && !sk::exists(winvm_dir() + "/installing"); }
const char *WINVM = "/usr/lib/delayos/delay-winvm";

// The "Windows VM" card of the settings window: requirements, the setup form (ISO, memory, disk, licence terms),
// the install progress, then the state with refresh / pause / remove
struct VmCard {
    Window *w = nullptr;
    Box *box = nullptr;
    std::map<std::string, std::string> st, chk;       // delay-winvm status / check
    std::string iso, stage, err;
    int pct = -1, ram_i = 0, disk_i = 0;
    bool agreed = false, busy = false;
    pid_t job = -1;                                    // delay-winvm create, while it runs
    std::function<void()> changed;                     // the app list's runtime choices follow the VM

    static std::map<std::string, std::string> kv(const std::string &out) {
        std::map<std::string, std::string> m;
        for (auto &l : sk::split(out, '\n')) { size_t e = l.find('='); if (e != std::string::npos) m[l.substr(0, e)] = l.substr(e + 1); }
        return m;
    }
    void refresh() {
        auto *out = new std::pair<std::string, std::string>;
        sk::work::run([out] { out->first = sk::pyout({WINVM, "status"}); out->second = sk::pyout({WINVM, "check"}); },
                      [this, out] { st = kv(out->first); chk = kv(out->second); delete out; build(); if (changed) changed(); });
    }
    std::vector<int> ram_opts() {   // MB: 4, 6, 8 GB, leaving the PC at least 4 GB
        int total = atoi(chk["ram_mb"].c_str());
        std::vector<int> v;
        for (int g : {4, 6, 8}) if (g == 4 || total - g * 1024 >= 4096) v.push_back(g * 1024);
        return v;
    }
    Label *text(Box *b, const std::string &s, int size = 12, bool warn = false) {
        auto *l = b->add<Label>(s, size);
        l->wrap = true; l->max_lines = 4;
        if (warn) l->color = Color::rgb(0xE6A817); else l->tone = Tone::Secondary;
        return l;
    }
    void build() {
        box->clear();
        auto *head = box->add<Box>(Box::Row, 12);
        auto *tile = head->add<Tile>();
        tile->name = "window-duplicate";
        tile->tint = theme::get().accent;
        tile->valign = Align::Start;
        auto *col = head->add<Box>(Box::Column, 4);
        col->stretch = 1;
        col->add<Label>(sk::tr("Windows VM"), 14, Weight::SemiBold);
        text(col, sk::tr("Wine으로 실행되지 않는 앱(Office, Adobe, AutoCAD 등)을 Windows VM에서 실행해 DelayOS 창으로 띄웁니다. Windows ISO와 라이선스는 직접 준비해야 합니다."));
        std::string s = st["state"];
        if (job > 0) build_progress(col);
        else if (s == "none" || s.empty()) build_setup(col);
        else if (s == "installing") {
            text(col, sk::tr("Windows 설치가 끝나지 않았습니다. 삭제한 뒤 다시 만드세요."), 12, true);
            auto *r = col->add<Box>(Box::Row, 8);
            r->add<Button>(sk::tr("삭제"), [this] { remove(); });
        } else build_ready(col, s);
        w->request_layout();
    }
    void build_setup(Box *col) {
        int total = atoi(chk["ram_mb"].c_str());
        bool kvm = chk["kvm"] == "1";
        std::string miss = chk["missing"];
        if (!kvm) { text(col, sk::tr("이 PC에서 가상화(KVM)를 쓸 수 없습니다. 펌웨어(BIOS) 설정에서 가상화를 켜세요."), 12, true); return; }
        if (total > 0 && total < 7680)
            text(col, sk::tr("이 PC의 메모리가 8GB보다 적어 권장하지 않습니다. Windows VM이 켜져 있는 동안 다른 앱이 느려질 수 있습니다."), 12, true);
        if (!miss.empty()) {
            auto *b = col->add<Button>(busy ? sk::tr("구성 요소 설치") + "…" : sk::tr("구성 요소 설치"), [this, miss] {
                busy = true; build();
                std::vector<std::string> argv = {"pkexec", "/usr/lib/delayos/delay-sys-helper", "install"};
                for (auto &p : sk::split(miss, ' ')) if (!p.empty()) argv.push_back(p);
                proc::Options o;
                o.on_exit = [this](int) { busy = false; refresh(); };
                proc::spawn(argv, std::move(o));
            });
            b->set_enabled(!busy);
            b->halign = Align::Start;
            return;
        }
        auto *r1 = col->add<Box>(Box::Row, 8);
        auto *pick = r1->add<Button>(sk::tr("Windows ISO 선택…"), [this] {
            portal::ChooserOptions o;
            o.title = sk::tr("Windows ISO 선택");
            o.filters = {{sk::tr("디스크 이미지 (*.iso)"), {"*.iso", "*.ISO"}}};
            o.current_folder = sk::home() + "/Downloads";
            portal::choose_file(o, [this](std::vector<std::string> uris) {
                if (!uris.empty()) { std::string p = portal::uri_to_path(uris[0]); if (!p.empty()) iso = p; }
                build();
            });
        });
        pick->valign = Align::Center;
        auto *name = r1->add<Label>(iso.empty() ? sk::tr("선택한 파일 없음") : sk::basename(iso), 12);
        name->tone = Tone::Secondary; name->valign = Align::Center; name->stretch = 1;
        auto *r2 = col->add<Box>(Box::Row, 8);
        auto rams = ram_opts();
        std::vector<std::string> rl;
        for (int m : rams) rl.push_back(std::to_string(m / 1024) + " GB");
        if (ram_i >= int(rams.size())) ram_i = 0;
        auto *l1 = r2->add<Label>(sk::tr("메모리"), 12); l1->valign = Align::Center;
        auto *d1 = r2->add<Dropdown>(rl, ram_i, [this](int i) { ram_i = i; });
        d1->fixed_w = 90; d1->valign = Align::Center;
        auto *l2 = r2->add<Label>(sk::tr("디스크"), 12); l2->valign = Align::Center;
        auto *d2 = r2->add<Dropdown>(std::vector<std::string>{"40 GB", "64 GB", "128 GB"}, disk_i, [this](int i) { disk_i = i; });
        d2->fixed_w = 90; d2->valign = Align::Center;
        text(col, sk::tr("Windows를 설치하려면 Microsoft 소프트웨어 사용 조건에 동의해야 합니다."));
        col->add<CheckBox>(sk::tr("Microsoft 소프트웨어 사용 조건에 동의합니다"), agreed,
                           [this](bool on) { agreed = on; build(); });
        if (!err.empty()) text(col, err, 12, true);
        auto *go = col->add<Button>(sk::tr("Windows VM 만들기"), [this] { create(); });
        go->variant = Button::Accent;
        go->halign = Align::Start;
        go->set_enabled(!iso.empty() && agreed);
    }
    void build_progress(Box *col) {
        static const std::map<std::string, std::string> names = {
            {"boot", "Windows 설치 프로그램 시작 중"}, {"install", "Windows 설치 중 (20~40분)"},
            {"apps", "앱 목록 가져오는 중"}, {"ready", "완료"}};
        auto it = names.find(stage);
        text(col, it != names.end() ? sk::tr(it->second) : sk::tr("준비 중"));
        auto *bar = col->add<ProgressBar>(pct < 0 ? 0.f : pct / 100.f);
        bar->indeterminate = pct < 0;
        bar->fixed_w = 300; bar->halign = Align::Start;
        auto *c = col->add<Button>(sk::tr("취소"), [this] { if (job > 0) ::kill(job, SIGTERM); });
        c->halign = Align::Start;
    }
    void build_ready(Box *col, const std::string &s) {
        std::string state = s == "running" ? sk::tr("실행 중") : s == "saved" ? sk::tr("일시 중지됨") : sk::tr("꺼짐");
        std::string info = state + " · " + sk::tr("메모리") + " " + std::to_string(atoi(st["ram"].c_str()) / 1024) + " GB · " +
                           sk::replace_all(sk::tr("앱 %1개"), "%1", st["apps"]);
        text(col, info);
        text(col, sk::tr("마지막 Windows 앱을 닫고 10분이 지나면 VM을 일시 중지해 메모리를 돌려줍니다."));
        auto *r = col->add<Box>(Box::Row, 8);
        r->add<Button>(sk::tr("앱 목록 새로고침"), [this] { run({WINVM, "sync"}); });
        if (s == "running") r->add<Button>(sk::tr("지금 일시 중지"), [this] { run({WINVM, "save"}); });
        r->add<Button>(sk::tr("삭제"), [this] {
            Dialog::open(w, sk::tr("Windows VM을 삭제할까요?"), sk::tr("VM 안의 Windows, 설치한 앱과 파일이 모두 지워지고 되돌릴 수 없습니다. 홈 폴더의 파일은 그대로 남습니다."),
                         {sk::tr("취소"), sk::tr("삭제")}, [this](int i) { if (i == 1) remove(); }, 1, 0);
        });
    }
    void run(std::vector<std::string> argv) {
        proc::Options o;
        o.on_exit = [this](int) { refresh(); };
        proc::spawn(argv, std::move(o));
    }
    void remove() { run({WINVM, "remove"}); }
    void create() {
        auto rams = ram_opts();
        int ram = rams.empty() ? 4096 : rams[std::min(ram_i, int(rams.size()) - 1)];
        static const int disks[] = {40, 64, 128};
        err.clear(); stage = "boot"; pct = -1;
        proc::Options o;
        o.on_line = [this](const std::string &l) {
            if (sk::starts(l, "STAGE ")) stage = l.substr(6);
            else if (sk::starts(l, "PROGRESS ")) pct = atoi(l.c_str() + 9);
            else if (sk::starts(l, "delay-winvm: ")) err = l.substr(13);
            build();
        };
        o.merge_stderr = true;
        o.on_exit = [this](int code) {
            job = -1;
            if (code != 0) {
                if (err.empty()) err = sk::tr("Windows VM을 만들지 못했습니다.");
                sk::run({WINVM, "remove"}, 60);
            }
            refresh();
        };
        job = proc::spawn({WINVM, "create", iso, std::to_string(ram), std::to_string(disks[disk_i])}, std::move(o));
        build();
    }
};
static VmCard vm;

struct Apps {
    Window *w = nullptr;
    Label *subtitle = nullptr, *empty = nullptr;
    Button *install = nullptr;
    Box *update_row = nullptr;          // proton-install exit 4: updates pending, nothing installed
    bool update_needed = false;
    Box *list = nullptr;
    bool proton = false, busy = false;
    std::map<std::string, std::string> names;
    std::set<std::string> asked;

    void build() {
        auto items = conf_read();
        subtitle->set_text(proton ? sk::tr("Windows 프로그램마다 Proton과 Wine 중 무엇으로 실행할지 정합니다. 자동 선택은 Proton을 사용합니다.")
                                  : sk::tr("Proton이 설치되어 있지 않아 모든 프로그램이 Wine으로 실행됩니다. 게임에는 Proton을 권장합니다."));
        install->set_visible(!proton);
        install->set_enabled(!busy);
        install->set_text(busy ? sk::tr("Proton 설치 (게임용)") + "…" : sk::tr("Proton 설치 (게임용)"));
        update_row->set_visible(!proton && update_needed && !busy);
        empty->set_visible(items.empty());
        list->clear();
        std::vector<std::string> values = proton ? std::vector<std::string>{"auto", "proton", "wine"} : std::vector<std::string>{"auto", "wine"};
        std::vector<std::string> labels = proton ? std::vector<std::string>{sk::tr("자동 선택"), "Proton", "Wine"}
                                                 : std::vector<std::string>{sk::tr("자동 선택"), "Wine"};
        if (winvm_present()) { values.push_back("vm"); labels.push_back(sk::tr("Windows VM")); }
        for (auto &[k, v] : items) {
            bool c = k.size() >= 3 && sk::lower(k.substr(0, 3)) == "c:/";
            std::string shown = c ? sk::replace_all(k, "/", "\\") : k;
            auto it = names.find(k);
            auto *row = list->add<SettingsRow>(it != names.end() ? it->second : tidy(k), shown);
            row->tile_icon = "window-duplicate";
            auto *ctl = row_box();
            int idx = int(std::find(values.begin(), values.end(), v) - values.begin());
            if (idx >= int(values.size())) idx = 0;
            std::string key = k;
            auto *dd = ctl->add<Dropdown>(labels, idx, [this, key, values](int i) { if (i >= 0 && i < int(values.size())) set_runtime(key, values[i]); });
            dd->fixed_w = 120;
            dd->valign = Align::Center;
            auto *fb = ctl->add<Button>(sk::tr("잊기"), [this, key] { forget(key); });
            fb->valign = Align::Center;
            row->set_control(ctl);
        }
        w->request_layout();
    }
    Box *row_box() { return row(8); }
    void reload() {
        build();
        std::vector<std::string> todo;
        for (auto &[k, v] : conf_read())
            if (!names.count(k) && !asked.count(k)) { todo.push_back(k); asked.insert(k); }
        if (todo.empty()) return;
        auto *res = new std::map<std::string, std::string>;
        sk::work::run([todo, res] {
            for (auto &k : todo) { std::string p = file_of(k); if (!p.empty()) (*res)[k] = product_name(p); }
        }, [this, res] {
            bool found = !res->empty();
            for (auto &[k, n] : *res) names[k] = n;
            delete res;
            if (found) build();
        });
    }
    void save(const std::vector<std::pair<std::string, std::string>> &e) {
        if (!conf_write(e)) fprintf(stderr, "delay-winengine: %s: %s\n", conf_path().c_str(), strerror(errno));
        // the dropdown that called us is deleted by build(): rebuild on the next loop turn
        Loop::get().defer([this] { build(); });
    }
    void set_runtime(const std::string &key, const std::string &value) {
        if (!valid(value)) return;
        auto e = conf_read();
        std::string kl = sk::lower(key);
        bool had = false;
        for (auto &x : e) if (sk::lower(x.first) == kl) { x.second = value; had = true; }
        if (!had) e.emplace_back(key, value);
        save(e);
    }
    void forget(const std::string &key) {
        auto e = conf_read();
        std::string kl = sk::lower(key);
        e.erase(std::remove_if(e.begin(), e.end(), [&](auto &x) { return sk::lower(x.first) == kl; }), e.end());
        save(e);
    }
    void install_proton() {
        if (busy || proton) return;
        busy = true;
        build();
        proc::Options o;
        // exit 4: system updates are pending, so the helper installed nothing (no partial upgrade): offer the normal
        // update flow, the user's choice (delay-store --updates)
        o.on_exit = [this](int code) { busy = false; update_needed = code == 4; proton = proton_present(); build(); };
        proc::spawn({"pkexec", "/usr/lib/delayos/delay-sys-helper", "proton-install"}, std::move(o));
    }
};
static Apps a;   // the settings window (one per session: main() hands later starts to it)

int run_settings() {
    a.proton = proton_present();
    auto *w = new Window(sk::tr("앱별 실행 방식"), "org.delayos.WinEngine", 640, 640);
    a.w = w;
    w->set_min_size(460, 300);
    auto *root = column(0);
    auto *head = root->add<Box>(Box::Column, 4);
    head->pad[0] = 20; head->pad[1] = 24; head->pad[3] = 24;
    head->add<Label>(sk::tr("앱별 실행 방식"), 20, Weight::SemiBold);
    a.subtitle = head->add<Label>("", 12);
    a.subtitle->tone = Tone::Secondary;
    a.subtitle->wrap = true;
    a.subtitle->max_lines = 3;
    a.install = head->add<Button>(sk::tr("Proton 설치 (게임용)"), [] { a.install_proton(); });
    a.install->variant = Button::Accent;
    a.install->halign = Align::Start;
    a.update_row = head->add<Box>(Box::Row, 10);
    {
        auto *l = a.update_row->add<Label>(sk::tr("먼저 시스템 업데이트가 필요합니다"), 12);
        l->color = Color::rgb(0xE6A817);
        l->valign = Align::Center;
        auto *b = a.update_row->add<Button>(sk::tr("시스템 업데이트"), [] { sk::detach({"delay-store", "--updates"}); });
        b->valign = Align::Center;
    }
    auto *sc = root->add<Scroll>();
    sc->stretch = 1;
    auto *body = column(6);
    body->pad[0] = 16; body->pad[1] = 24; body->pad[2] = 20; body->pad[3] = 24;
    // settings.qml: the empty text 24 px under the header, the list 16 px under it
    a.empty = body->add<Label>(sk::tr("아직 기억된 프로그램이 없습니다. Proton으로 시작되지 않은 프로그램을 Wine으로 실행하면 여기에 나타납니다."), 12);
    a.empty->tone = Tone::Secondary;
    a.empty->wrap = true;
    a.empty->max_lines = 4;
    a.list = body->add<Box>(Box::Column, 6);
    body->add<Spacer>(12, 0);
    vm.w = w;
    vm.box = body->add<Card>();
    vm.changed = [] { a.build(); };
    sc->set_content(body);
    w->set_root(root);
    w->remember_size("org.delayos.WinEngine.settings");
    // the VM card is not refreshed while Windows installs (its progress comes from delay-winvm create)
    w->on_active_changed = [](bool on) { if (on) { a.reload(); if (vm.job <= 0) vm.refresh(); } };
    a.reload();
    vm.refresh();
    w->show();
    return app::run();
}

// ---------------------------------------------------------------- fallback question (fallback.qml + FallbackAsk)
int run_fallback(const std::string &path) {
    static bool done = false;
    static auto answer = [](const std::string &c) {
        if (done) return;
        done = true;
        std::string v = (c == "wine-always" || c == "wine-once") ? c : "cancel";
        v += "\n";
        if (write(1, v.data(), v.size()) < 0) {}
    };
    static std::string name;
    std::string p = abspath(path);
    name = tidy(p);
    auto *w = new Window(T_title(), "org.delayos.WinEngine", 420, 164);
    w->set_min_size(420, 164);
    w->set_max_size(420, 164);   // fallback.qml: fixed size
    auto *root = column(0);
    root->pad[0] = 16; root->pad[1] = 20; root->pad[2] = 16; root->pad[3] = 20;
    auto *top = root->add<Box>(Box::Row, 16);
    auto *tile = top->add<Tile>();
    tile->name = "dialog-warning";
    tile->tint = Color::rgb(0xE6A817);
    tile->valign = Align::Start;
    auto *col = top->add<Box>(Box::Column, 2);
    col->stretch = 1;
    static Label *title = nullptr;
    title = col->add<Label>(name, 16, Weight::SemiBold);
    auto *sub = col->add<Label>(sk::tr("이 앱이 Proton으로 시작되지 않았습니다. Wine으로 다시 시도할까요?"), 12);
    sub->tone = Tone::Secondary;
    sub->wrap = true;
    sub->max_lines = 3;
    auto *chk_row = root->add<Box>(Box::Row, 0);
    chk_row->pad[0] = 8; chk_row->pad[3] = 56;
    static CheckBox *always = nullptr;
    always = chk_row->add<CheckBox>(sk::tr("이 앱은 항상 Wine으로 실행"), true);
    root->add<Spacer>(0, 1);
    auto *btns = root->add<Box>(Box::Row, 8);
    btns->halign = Align::End;
    btns->add<Button>(sk::tr("취소"), [] { answer("cancel"); app::quit(0); });
    auto *tryb = btns->add<Button>(sk::tr("Wine으로 시도"), [] { answer(always->checked() ? "wine-always" : "wine-once"); app::quit(0); });
    tryb->variant = Button::Accent;
    w->set_root(root);
    w->set_focus(tryb, true);
    w->on_key = [](const KeyEvent &e) {
        if (e.pressed && e.sym == XKB_KEY_Escape) { answer("cancel"); app::quit(0); return true; }
        return false;
    };
    w->on_close = [] { answer("cancel"); return true; };
    sk::work::run([p, out = &name] { std::string n = product_name(p); Loop::get().defer([out, n] {
        if (n != *out) { *out = n; title->set_text(n); } }); }, [] {});
    w->show();
    int rc = app::run();
    answer("cancel");
    return rc;
}

// ---------------------------------------------------------------- anti-cheat (anticheat.json, after the hand-over)
std::string anticheat_of(const std::string &path) {
    std::string s;
    if (!sk::read_file("/usr/share/delayos/wine/anticheat.json", s)) return "";
    bool ok = false;
    sk::Json j = sk::Json::parse(s, &ok);
    if (!ok) return "";
    std::string base = sk::lower(sk::basename(path));
    for (auto &g : j["games"].items()) {
        for (auto &pat : g["exe_names"].items()) {
            if (pat.is_str() && fnmatch(pat.s().c_str(), base.c_str(), 0) == 0) {
                std::string r = g["reason"].str();
                std::string t = r.empty() ? "" : sk::tr(r);
                if (t.empty()) t = sk::replace_all(sk::tr("%s은(는) 안티치트 때문에 DelayOS에서 실행되지 않습니다."), "%s", g["name"].str());
                return t;
            }
        }
    }
    return "";
}

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++)
        if (argv[i][0]) args.emplace_back(argv[i]);
    auto has = [&](const char *f) { return std::find(args.begin(), args.end(), f) != args.end(); };
    std::vector<std::string> files;
    for (auto &a : args)
        if (!sk::starts(a, "--")) files.push_back(a);
    std::string mode = has("--fallback") ? "fallback" : (has("--settings") || files.empty()) ? "settings" : "open";
    if (mode == "fallback" && files.empty()) {
        fputs("usage: delay-winengine [--mac] FILE | --fallback FILE | --settings\n", stderr);
        return 2;
    }
    std::string path = files.empty() ? "" : files[0];
    if (sk::starts(path, "file://")) {
        std::string u;
        for (size_t i = 7; i < path.size(); i++) {
            if (path[i] == '%' && i + 2 < path.size() && isxdigit((unsigned char)path[i + 1]) && isxdigit((unsigned char)path[i + 2])) {
                u += char(strtol(path.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2;
            } else u += path[i];
        }
        path = u;
    }
    std::string low = sk::lower(path);
    if (mode == "open" && (has("--mac") || sk::ends(low, ".dmg") || sk::ends(low, ".pkg") || sk::ends(low, ".mpkg"))) {
        execl("/usr/bin/delay-macapps", "delay-macapps", path.c_str(), (char *)nullptr);
        return 127;
    }
    std::string ac = (mode == "open" && !has("--force")) ? anticheat_of(path) : "";
    if (!app::init(argc, argv, nullptr)) return 1;
    if (mode == "settings") {
        // one settings window: the tray's Windows button and the Start entry bring the open one forward
        if (sk::instance::forward("org.delayos.WinEngine.settings", args)) return 0;
        sk::instance::listen("org.delayos.WinEngine.settings", [](std::vector<std::string>, std::string token) {
            if (a.w) a.w->activate(token);
        });
        int rc = run_settings();
        sk::instance::release();
        return rc;
    }
    if (mode == "fallback") return run_fallback(path);
    return run_open(path, ac);
}
