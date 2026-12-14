// 하는 일: kit.h 구현.
#include "session/kit.h"
#include "bar/bar.h"
#include "core/config.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "gfx/image.h"
#include "wl/protocols.h"
#include "wl/wl.h"
#include <cerrno>
#include <csignal>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/epoll.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace ds::s3 {

static float lin(float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); }

Color text_on_accent() {
    Color a = theme::get().accent;
    float l = .2126f * lin(a.r / 255.f) + .7152f * lin(a.g / 255.f) + .0722f * lin(a.b / 255.f);
    return l > .198f ? Color::rgb(0x14161C) : Color::rgb(0xFFFFFF);
}
Color mix(Color a, Color b, float t) {
    auto m = [t](uint8_t x, uint8_t y) { return uint8_t(x + (y - x) * t + .5f); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
Color accent_text() {
    Color a = theme::get().accent;
    if (!theme::get().dark) return a;
    Color w = Color::rgb(0xFFFFFF);
    Color r = mix(a, w, .32f);   // Qt.tint(accent, white 32 %)
    r.a = 255;
    return r;
}

void surface_bg(Canvas &c, float w, float h, float radius, Color tint, Color rim_c, bool light_edge) {
    surface_bg_at(c, Rect{0, 0, w, h}, radius, tint, rim_c, light_edge);
}
void surface_bg_at(Canvas &c, const Rect &b, float radius, Color tint, Color rim_c, bool light_edge) {
    float w = b.w;
    c.round(b, radius, tint);
    c.border(b, radius, 1, rim_c);
    if (!light_edge) return;
    // SLight edge: 1 px line at y .5, inset radius*0.8, accent alpha 0 → peak → 0
    const auto &t = theme::get();
    float peak = t.dark ? .45f : .35f;
    float x0 = radius * .8f, ew = w - 2 * x0;
    if (ew <= 0) return;
    constexpr int steps = 32;
    for (int i = 0; i < steps; i++) {
        float u = (i + .5f) / steps;
        float a = peak * (1 - std::fabs(u * 2 - 1));
        c.fill(Rect{b.x + x0 + ew * float(i) / steps, b.y, ew / float(steps) + .25f, 1}, t.accent.with_alpha(a));
    }
}

bool glyph_at(Canvas &c, std::string_view name, float x, float y, float size, Color col, float stroke) {
    int px = int(std::lround(size * c.scale()));
    pixman_image_t *m = glyph::mask(name, px, stroke);
    if (!m) return false;
    c.mask(m, c.px(x), c.px(y), col);
    return true;
}
bool glyph(Canvas &c, std::string_view name, const Rect &r, float size, Color col, float stroke) {
    return glyph_at(c, name, r.x + (r.w - size) / 2, r.y + (r.h - size) / 2, size, col, stroke);
}
bool icon(Canvas &c, std::string_view name, const Rect &r, float size, float alpha) {
    if (name.empty()) return false;
    int px = int(std::lround(size * c.scale()));
    pixman_image_t *im = icon::get(name, px);
    if (!im) return false;
    c.image(im, r.x + (r.w - size) / 2, r.y + (r.h - size) / 2, alpha);
    return true;
}

// ---- wrap
namespace {
// byte offsets where a line may break: after spaces, and before/after CJK characters
void break_points(std::string_view s, std::vector<size_t> &bp) {
    bp.clear();
    size_t i = 0;
    while (i < s.size()) {
        unsigned char ch = (unsigned char)s[i];
        size_t n = ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
        if (i + n > s.size()) n = s.size() - i;
        uint32_t cp = ch;
        if (n == 3) cp = (ch & 0x0F) << 12 | (s[i + 1] & 0x3F) << 6 | (s[i + 2] & 0x3F);
        bool cjk = (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
                   (cp >= 0x3040 && cp <= 0x30FF);
        // Korean words break at spaces like English (keep-all), Chinese/Japanese anywhere
        if (cjk && !(cp >= 0xAC00 && cp <= 0xD7AF) && i > 0) bp.push_back(i);
        i += n;
        if (ch == ' ' || ch == '\t' || ch == '-' || (cjk && !(cp >= 0xAC00 && cp <= 0xD7AF))) bp.push_back(i);
    }
    if (bp.empty() || bp.back() != s.size()) bp.push_back(s.size());
}
std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
}

void wrap(std::vector<TextLayout> &out, std::string_view text, float size, Weight w, float scale, float width, int max_lines) {
    out.clear();
    std::vector<size_t> bp;
    std::string_view rest = trim_sv(text);
    TextLayout probe;
    while (!rest.empty() && int(out.size()) < max_lines) {
        out.emplace_back();
        if (int(out.size()) == max_lines) { out.back().set(rest, size, w, scale, width); break; }
        probe.set(rest, size, w, scale);
        if (probe.width() <= width) { out.back().set(rest, size, w, scale, width); break; }
        break_points(rest, bp);
        // largest break point whose prefix fits (binary search: log n shapings per line)
        size_t lo = 0, hi = bp.size();
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            probe.set(trim_sv(rest.substr(0, bp[mid])), size, w, scale);
            if (probe.width() <= width) lo = mid + 1; else hi = mid;
        }
        size_t cut = lo ? bp[lo - 1] : 0;
        if (!cut) {
            // one word wider than the line: cut it by characters
            size_t i = 0, last = 0;
            while (i < rest.size()) {
                unsigned char ch = (unsigned char)rest[i];
                size_t n = ch < 0x80 ? 1 : ch < 0xE0 ? 2 : ch < 0xF0 ? 3 : 4;
                probe.set(rest.substr(0, i + n), size, w, scale);
                if (probe.width() > width) break;
                i += n;
                last = i;
            }
            cut = last ? last : 1;
        }
        out.back().set(trim_sv(rest.substr(0, cut)), size, w, scale, width);
        rest = trim_sv(rest.substr(cut));
    }
}

// ---- motion
void Anim::start(int dur) { t0 = Loop::now_us(); ms = dur; }
float Anim::t() const {
    if (ms <= 0) return 1.f;
    float v = float(Loop::now_us() - t0) / (ms * 1000.f);
    return v < 0 ? 0 : v > 1 ? 1 : v;
}
float ease_out_back(float t, float s) {
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float u = t - 1;
    return 1 + (s + 1) * u * u * u + s * u * u;
}

// ---- processes
void read_cmd(const std::vector<std::string> &argv, std::function<void(int, std::string)> cb) {
    int p[2];
    if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) { cb(-1, {}); return; }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&at, &none);
    sigset_t def;
    sigemptyset(&def);
    sigaddset(&def, SIGPIPE);
    sigaddset(&def, SIGCHLD);
    posix_spawnattr_setsigdefault(&at, &def);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSID);
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid;
    int rc = posix_spawnp(&pid, av[0], &fa, &at, av.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(p[1]);
    if (rc != 0) { close(p[0]); cb(-1, {}); return; }
    // SIGCHLD is ignored by main (children are reaped by the kernel): status = 0 when output came
    struct St { int fd, id; std::string out; std::function<void(int, std::string)> cb; };
    auto *st = new St{p[0], -1, {}, std::move(cb)};
    st->id = Loop::get().watch(p[0], EPOLLIN, [st](uint32_t) {
        char buf[4096];
        for (;;) {
            ssize_t n = read(st->fd, buf, sizeof buf);
            if (n > 0) { if (st->out.size() < 65536) st->out.append(buf, size_t(n)); continue; }
            if (n < 0 && errno == EAGAIN) return;
            break;   // EOF or error: the program ended
        }
        Loop::get().unwatch(st->id);
        close(st->fd);
        auto f = std::move(st->cb);
        std::string o = std::move(st->out);
        delete st;
        f(0, std::move(o));
    });
}

// ---- D-Bus
namespace {
struct Slot { Reply r; };
int on_reply(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *s = static_cast<Slot *>(ud);
    if (s->r) s->r(sd_bus_message_is_method_error(m, nullptr) ? nullptr : m);
    return 0;
}
void destroy_slot(void *ud) { delete static_cast<Slot *>(ud); }
void send(sd_bus *bus, sd_bus_message *m, Reply r) {
    if (!r) {
        sd_bus_message_set_expect_reply(m, 0);
        sd_bus_send(bus, m, nullptr);
        return;
    }
    auto *s = new Slot{std::move(r)};
    sd_bus_slot *slot = nullptr;
    if (sd_bus_call_async(bus, &slot, m, on_reply, s, 25 * 1000 * 1000) < 0) { auto f = std::move(s->r); delete s; f(nullptr); return; }
    sd_bus_slot_set_destroy_callback(slot, destroy_slot);
    sd_bus_slot_set_floating(slot, 1);
}
}

void call(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *member,
          const std::function<void(sd_bus_message *)> &fill, Reply on_reply) {
    if (!bus) { if (on_reply) on_reply(nullptr); return; }
    sd_bus_message *m = nullptr;
    if (sd_bus_message_new_method_call(bus, &m, dest, path, iface, member) < 0) { if (on_reply) on_reply(nullptr); return; }
    if (fill) fill(m);
    send(bus, m, std::move(on_reply));
    sd_bus_message_unref(m);
}

void get_prop(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *prop, Reply r) {
    call(bus, dest, path, "org.freedesktop.DBus.Properties", "Get",
         [&](sd_bus_message *m) { sd_bus_message_append(m, "ss", iface, prop); },
         [r = std::move(r)](sd_bus_message *m) { r(m); });
}

void get_all(sd_bus *bus, const char *dest, const char *path, const char *iface,
             std::function<void(const char *, sd_bus_message *)> each, std::function<void(bool)> done) {
    call(bus, dest, path, "org.freedesktop.DBus.Properties", "GetAll",
         [&](sd_bus_message *m) { sd_bus_message_append(m, "s", iface); },
         [each = std::move(each), done = std::move(done)](sd_bus_message *m) {
             if (m) each_dict(m, each);
             if (done) done(m != nullptr);
         });
}

void set_prop_b(sd_bus *bus, const char *dest, const char *path, const char *iface, const char *prop, bool v) {
    call(bus, dest, path, "org.freedesktop.DBus.Properties", "Set",
         [&](sd_bus_message *m) { sd_bus_message_append(m, "ssv", iface, prop, "b", int(v)); }, [](sd_bus_message *) {});
}

void each_dict(sd_bus_message *m, const std::function<void(const char *, sd_bus_message *)> &fn) {
    if (sd_bus_message_enter_container(m, 'a', "{sv}") <= 0) return;
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *k = nullptr;
        sd_bus_message_read(m, "s", &k);
        // fn reads the variant (var_*) or leaves it: skip whatever is left in the entry
        fn(k ? k : "", m);
        sd_bus_message_skip(m, nullptr);
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
}

namespace {
template <class T> bool var_basic(sd_bus_message *m, char type, T &out) {
    char t;
    const char *contents;
    if (sd_bus_message_peek_type(m, &t, &contents) <= 0) return false;
    if (t == 'v') {
        if (!contents || contents[0] != type || contents[1]) { sd_bus_message_skip(m, "v"); return false; }
        sd_bus_message_enter_container(m, 'v', contents);
        bool ok = sd_bus_message_read_basic(m, type, &out) > 0;
        sd_bus_message_exit_container(m);
        return ok;
    }
    if (t != type) return false;
    return sd_bus_message_read_basic(m, type, &out) > 0;
}
}
bool var_bool(sd_bus_message *m, bool &out) { int v = 0; if (!var_basic(m, 'b', v)) return false; out = v; return true; }
bool var_u32(sd_bus_message *m, uint32_t &out) { return var_basic(m, 'u', out); }
bool var_i32(sd_bus_message *m, int32_t &out) { return var_basic(m, 'i', out); }
bool var_double(sd_bus_message *m, double &out) { return var_basic(m, 'd', out); }
bool var_str(sd_bus_message *m, std::string &out) {
    char t;
    const char *contents;
    if (sd_bus_message_peek_type(m, &t, &contents) <= 0) return false;
    bool in = false;
    if (t == 'v') {
        if (!contents || (contents[0] != 's' && contents[0] != 'o') || contents[1]) { sd_bus_message_skip(m, "v"); return false; }
        sd_bus_message_enter_container(m, 'v', contents);
        t = contents[0];
        in = true;
    }
    const char *s = nullptr;
    bool ok = (t == 's' || t == 'o') && sd_bus_message_read_basic(m, t, &s) > 0;
    if (ok) out = s ? s : "";
    if (in) sd_bus_message_exit_container(m);
    return ok;
}
bool var_strv(sd_bus_message *m, std::vector<std::string> &out) {
    char t;
    const char *contents;
    if (sd_bus_message_peek_type(m, &t, &contents) <= 0) return false;
    bool in = false;
    if (t == 'v') {
        if (!contents || (strcmp(contents, "as") && strcmp(contents, "ao"))) { sd_bus_message_skip(m, "v"); return false; }
        sd_bus_message_enter_container(m, 'v', contents);
        in = true;
        contents += 1;
    } else if (t == 'a') {
        if (!contents || (strcmp(contents, "s") && strcmp(contents, "o"))) return false;
    } else return false;
    char et = contents[0] == 'a' ? contents[1] : contents[0];
    out.clear();
    if (sd_bus_message_enter_container(m, 'a', et == 'o' ? "o" : "s") > 0) {
        const char *s;
        while (sd_bus_message_read_basic(m, et, &s) > 0) out.emplace_back(s);
        sd_bus_message_exit_container(m);
    }
    if (in) sd_bus_message_exit_container(m);
    return true;
}

void on_props(sd_bus *bus, const char *sender, const char *path, const char *iface,
              std::function<void(const char *, sd_bus_message *)> fn) {
    if (!bus) return;
    struct H { std::string iface; std::function<void(const char *, sd_bus_message *)> fn; };
    auto *h = new H{iface ? iface : "", std::move(fn)};
    std::string rule = "type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'";
    if (sender) rule += std::string(",sender='") + sender + "'";
    if (path) {
        size_t n = strlen(path);
        if (n > 1 && path[n - 1] == '*') rule += std::string(",path_namespace='") + std::string(path, n - 2) + "'";
        else rule += std::string(",path='") + path + "'";
    }
    if (iface) rule += std::string(",arg0='") + iface + "'";
    sd_bus_add_match_async(bus, nullptr, rule.c_str(), [](sd_bus_message *m, void *ud, sd_bus_error *) -> int {
        auto *h = static_cast<H *>(ud);
        const char *ifc = nullptr;
        if (sd_bus_message_read(m, "s", &ifc) < 0) return 0;
        if (!h->iface.empty() && h->iface != ifc) return 0;
        h->fn(sd_bus_message_get_path(m), m);
        return 0;
    }, nullptr, h);
}

bool authorized(const char *action) {
    std::string v = config::get("kdeglobals", "KDE Action Restrictions", action, "true");
    return v != "false";
}

} // namespace ds::s3

namespace ds::s3 {
BarEdge bar_edge() {
    bool split = config::get("delayosrc", "Shell", "layout", "split") != "taskbar";
    if (split) return {true, Bar::kDockGap + Bar::kDockH + 10, Bar::kDockGap};
    return {false, Bar::kHeight + 10, 12};
}
}
namespace ds::s3 {
float out_lw() {
    auto &o = Wl::get().outputs;
    if (o.empty()) return 1920;
    if (o[0]->lw) return float(o[0]->lw);
    return o[0]->width ? float(o[0]->width) : 1920.f;
}
float out_lh() {
    auto &o = Wl::get().outputs;
    if (o.empty()) return 1080;
    if (o[0]->lh) return float(o[0]->lh);
    return o[0]->height ? float(o[0]->height) : 1080.f;
}
}
namespace ds::s3 {
void hand_cursor(bool on) {
    Wl::get().set_cursor(on ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
}
}
namespace ds::s3 {
namespace { const void *g_cc_who = nullptr; bool g_cc_notes = false; }
void cc_set_opener(const void *who, bool notes) { g_cc_who = who; g_cc_notes = notes; }
const void *cc_opener() { return g_cc_who; }
bool cc_take_notes_first() { bool n = g_cc_notes; g_cc_notes = false; return n; }
const void *cc_notes_opener() { static const char token = 0; return &token; }
}
