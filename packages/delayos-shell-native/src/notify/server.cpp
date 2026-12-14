// 하는 일: server.h 구현. sd-bus 객체 하나(/org/freedesktop/Notifications)로 명세의 메서드/신호와
//          KDE 확장(Inhibit, UnInhibit, Inhibited 속성)을 제공해요.
#include "notify/server.h"
#include "bar/tasks.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/image.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <unistd.h>

namespace ds::s3::notify {
Signal<uint32_t> added, updated, removed;
Signal<> dnd_changed;

Note::~Note() { if (image) pixman_image_unref(image); }

namespace {
constexpr const char *PATH = "/org/freedesktop/Notifications", *IFACE = "org.freedesktop.Notifications";
constexpr size_t kMaxHistory = 200;
std::vector<Note *> g_all;
uint32_t g_next = 1;
sd_bus_slot *g_vt = nullptr;

struct Inhibition { uint32_t cookie; std::string sender, app, reason; sd_bus_slot *watch; };
std::vector<Inhibition> g_inh;
uint32_t g_next_cookie = 1;
time_t g_until = 0;            // plasmanotifyrc [DoNotDisturb] Until
int g_dnd_timer = -1;
bool g_last_dnd = false;
// full screen (a game, a video): banners wait in the list, one summary when it ends. plasmanotifyrc [DoNotDisturb]
// WhenFullscreen, KDE's own key (on unless "false")
bool g_fs_opt = true, g_fs = false;
int g_fs_held = 0;

void emit_closed(uint32_t id, uint32_t reason) {
    sd_bus_emit_signal(bus::session(), PATH, IFACE, "NotificationClosed", "uu", id, reason);
}

// ---- DND
time_t parse_until(const std::string &v) {
    // KConfig writes a QDateTime as "yyyy,M,d,h,m,s[.ms]" in local time
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    double s = 0;
    if (sscanf(v.c_str(), "%d,%d,%d,%d,%d,%lf", &y, &mo, &d, &h, &mi, &s) < 3 || y < 1970) return 0;
    tm t{};
    t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_sec = int(s);
    t.tm_isdst = -1;
    return mktime(&t);
}
void dnd_eval();
void fs_eval();
void arm_dnd_timer() {
    if (g_dnd_timer >= 0) { Loop::get().cancel(g_dnd_timer); g_dnd_timer = -1; }
    time_t now = time(nullptr);
    if (g_until > now) {
        // NT-22: wake at the end time, at most ~24 days per step (timer range)
        long long ms = (long long)(g_until - now) * 1000 + 50;
        if (ms > 24LL * 24 * 3600 * 1000) ms = 24LL * 24 * 3600 * 1000;
        g_dnd_timer = Loop::get().after(int(ms), [] { g_dnd_timer = -1; dnd_eval(); });
    }
}
void dnd_eval() {
    bool d = dnd();
    if (d != g_last_dnd) {
        g_last_dnd = d;
        sd_bus_emit_properties_changed(bus::session(), PATH, IFACE, "Inhibited", nullptr);
        dnd_changed.emit();
    }
    arm_dnd_timer();
}
void post_fs_summary() {
    auto n = std::make_unique<Note>();
    n->app = _("Notifications");
    n->app_icon = "notifications";
    char b[160];
    snprintf(b, sizeof b, _("Notifications while in full screen: %d"), g_fs_held);
    n->summary = b;
    n->body = _("See them in the Control Center");
    n->when = time(nullptr);
    n->during_inhibit = dnd();
    n->id = g_next++;
    if (!g_next) g_next = 1;
    uint32_t id = n->id;
    g_all.insert(g_all.begin(), n.release());
    added.emit(id);
}
void fs_eval() {
    bool f = false;
    if (g_fs_opt)
        for (auto *w : tasks::all())
            if (w->ready && w->active() && w->fullscreen() && !w->minimized()) { f = true; break; }
    if (f == g_fs) return;
    g_fs = f;
    int held = g_fs_held;
    g_fs_held = 0;
    dnd_eval();
    if (!f && held > 0) { g_fs_held = held; post_fs_summary(); g_fs_held = 0; }
}
void read_rc() {
    config::forget("plasmanotifyrc");
    g_until = parse_until(config::get("plasmanotifyrc", "DoNotDisturb", "Until"));
    g_fs_opt = config::get("plasmanotifyrc", "DoNotDisturb", "WhenFullscreen", "true") != "false";
    fs_eval();
    dnd_eval();
}
void watch_rc() {
    // NT-20: changes by other programs apply at once. KConfig replaces the file (rename), so watch the folder.
    const char *home = getenv("HOME");
    if (!home) return;
    int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (fd < 0) return;
    std::string dir = std::string(home) + "/.config";
    if (inotify_add_watch(fd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO) < 0) { close(fd); return; }
    Loop::get().watch(fd, EPOLLIN, [fd](uint32_t) {
        alignas(inotify_event) char buf[4096];
        bool hit = false;
        ssize_t n;
        while ((n = read(fd, buf, sizeof buf)) > 0)
            for (char *p = buf; p < buf + n;) {
                auto *e = reinterpret_cast<inotify_event *>(p);
                if (e->len && !strcmp(e->name, "plasmanotifyrc")) hit = true;
                p += sizeof(inotify_event) + e->len;
            }
        if (hit) read_rc();
    });
}

// ---- inhibitions: dropped when the holder leaves the bus
void drop_inhibition(size_t i) {
    if (g_inh[i].watch) sd_bus_slot_unref(g_inh[i].watch);
    g_inh.erase(g_inh.begin() + long(i));
    dnd_eval();
}
int on_holder_gone(sd_bus_message *m, void *, sd_bus_error *) {
    const char *name = nullptr, *o = nullptr, *n = nullptr;
    if (sd_bus_message_read(m, "sss", &name, &o, &n) < 0 || !name || (n && *n)) return 0;
    for (size_t i = g_inh.size(); i-- > 0;) if (g_inh[i].sender == name) drop_inhibition(i);
    return 0;
}

// ---- images
pixman_image_t *image_from_data(sd_bus_message *m) {
    // (iiibiiay): width, height, rowstride, has_alpha, bits, channels, data
    if (sd_bus_message_enter_container(m, 'v', "(iiibiiay)") <= 0) return nullptr;
    pixman_image_t *out = nullptr;
    int32_t w, h, stride, bits, ch;
    int alpha;
    const void *data = nullptr;
    size_t len = 0;
    if (sd_bus_message_enter_container(m, 'r', "iiibiiay") > 0) {
        if (sd_bus_message_read(m, "iiibii", &w, &h, &stride, &alpha, &bits, &ch) > 0 &&
            sd_bus_message_read_array(m, 'y', &data, &len) >= 0 && w > 0 && h > 0 && bits == 8 && (ch == 3 || ch == 4) &&
            size_t(stride) * size_t(h - 1) + size_t(w * ch) <= len && w <= 4096 && h <= 4096) {
            // downscale on the way in: banners draw 22 px, the list 18 px; keep at most 96 px (memory)
            int dw = w, dh = h;
            if (dw > 96 || dh > 96) { float k = 96.f / float(std::max(w, h)); dw = std::max(1, int(w * k)); dh = std::max(1, int(h * k)); }
            out = pixman_image_create_bits(PIXMAN_a8r8g8b8, dw, dh, nullptr, 0);
            auto *dst = reinterpret_cast<uint32_t *>(pixman_image_get_data(out));
            int ds_ = pixman_image_get_stride(out) / 4;
            auto *src = static_cast<const uint8_t *>(data);
            for (int y = 0; y < dh; y++)
                for (int x = 0; x < dw; x++) {
                    const uint8_t *p = src + size_t(y * h / dh) * size_t(stride) + size_t(x * w / dw) * size_t(ch);
                    uint32_t a = ch == 4 && alpha ? p[3] : 255;
                    dst[y * ds_ + x] = a << 24 | (p[0] * a / 255) << 16 | (p[1] * a / 255) << 8 | (p[2] * a / 255);
                }
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return out;
}

std::string strip_html(std::string s) {
    std::string o;
    o.reserve(s.size());
    bool tag = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '<') { tag = true; continue; }
        if (tag) { if (c == '>') tag = false; continue; }
        if (c == '&') {
            static const struct { const char *e; char c; } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&#39;", '\''}};
            bool done = false;
            for (auto &x : ent) {
                size_t n = strlen(x.e);
                if (!s.compare(i, n, x.e)) { o += x.c; i += n - 1; done = true; break; }
            }
            if (done) continue;
        }
        o += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    }
    return o;
}

void trim_history() {
    while (g_all.size() > kMaxHistory) {
        Note *n = g_all.back();
        g_all.pop_back();
        uint32_t id = n->id;
        delete n;
        removed.emit(id);
    }
}

// ---- D-Bus methods
int m_notify(sd_bus_message *m, void *, sd_bus_error *) {
    const char *app = "", *icon = "", *summary = "", *body = "";
    uint32_t replaces = 0;
    if (sd_bus_message_read(m, "susss", &app, &replaces, &icon, &summary, &body) < 0) return -EINVAL;
    auto n = std::make_unique<Note>();
    n->app = app ? app : "";
    n->app_icon = icon ? icon : "";
    n->summary = summary ? summary : "";
    n->body = strip_html(body ? body : "");
    n->sender = sd_bus_message_get_sender(m) ? sd_bus_message_get_sender(m) : "";
    if (sd_bus_message_enter_container(m, 'a', "s") > 0) {
        const char *k, *l;
        while (sd_bus_message_read(m, "ss", &k, &l) > 0) {
            if (!strcmp(k, "default")) n->has_default = true;
            else if (strcmp(k, "inline-reply")) n->actions.emplace_back(k, l ? l : "");
        }
        sd_bus_message_exit_container(m);
    }
    if (sd_bus_message_enter_container(m, 'a', "{sv}") > 0) {
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *k = nullptr;
            sd_bus_message_read(m, "s", &k);
            const char *c = nullptr;
            char t = 0;
            sd_bus_message_peek_type(m, &t, &c);
            std::string key = k ? k : "";
            if ((key == "image-data" || key == "image_data" || key == "icon_data") && !n->image && c && !strcmp(c, "(iiibiiay)")) {
                n->image = image_from_data(m);
            } else if (key == "urgency" && c && (c[0] == 'y' || c[0] == 'u' || c[0] == 'i')) {
                sd_bus_message_enter_container(m, 'v', c);
                if (c[0] == 'y') { uint8_t u; sd_bus_message_read_basic(m, 'y', &u); n->urgency = u; }
                else { uint32_t u; sd_bus_message_read_basic(m, c[0], &u); n->urgency = uint8_t(u); }
                sd_bus_message_exit_container(m);
            } else if ((key == "image-path" || key == "image_path" || key == "desktop-entry" || key == "x-kde-appname") && c && !strcmp(c, "s")) {
                const char *v = nullptr;
                sd_bus_message_enter_container(m, 'v', "s");
                sd_bus_message_read_basic(m, 's', &v);
                sd_bus_message_exit_container(m);
                if (v && key[0] == 'i') {
                    std::string p = v;
                    if (!p.compare(0, 7, "file://")) p = p.substr(7);
                    if (!p.empty() && p[0] == '/') { if (!n->image) n->image = icon::load_file(p.c_str(), 64, 64); }
                    else n->icon_name = p;
                } else if (v && key == "desktop-entry") n->desktop = v;
            } else if ((key == "transient" || key == "resident") && c && !strcmp(c, "b")) {
                int b = 0;
                sd_bus_message_enter_container(m, 'v', "b");
                sd_bus_message_read_basic(m, 'b', &b);
                sd_bus_message_exit_container(m);
                (key == "transient" ? n->transient : n->resident) = b;
            }
            sd_bus_message_skip(m, nullptr);
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
    }
    if (n->app.empty() && !n->desktop.empty()) {
        std::string d = launch::desktop_path(n->desktop);
        if (!d.empty()) n->app = config::get(d, "Desktop Entry", "Name");
    }
    if (n->app_icon.empty() && !n->desktop.empty()) {
        std::string d = launch::desktop_path(n->desktop);
        n->app_icon = d.empty() ? n->desktop : config::get(d, "Desktop Entry", "Icon", n->desktop);
    }
    n->when = time(nullptr);
    n->during_inhibit = dnd() && n->urgency < 2;
    // same-id replace (NT-14): content refreshed in place, position kept
    if (replaces) {
        for (auto *&o : g_all)
            if (o->id == replaces) {
                n->id = replaces;
                n->expired = o->expired;
                n->during_inhibit = o->during_inhibit;
                delete o;
                o = n.release();
                updated.emit(replaces);
                return sd_bus_reply_method_return(m, "u", replaces);
            }
    }
    if (n->during_inhibit && g_fs && !dnd_user() && g_inh.empty()) g_fs_held++;   // for the summary
    uint32_t id = g_next++;
    if (!g_next) g_next = 1;
    n->id = id;
    g_all.insert(g_all.begin(), n.release());
    trim_history();
    added.emit(id);
    return sd_bus_reply_method_return(m, "u", id);
}

int m_close(sd_bus_message *m, void *, sd_bus_error *) {
    uint32_t id = 0;
    sd_bus_message_read(m, "u", &id);
    for (size_t i = 0; i < g_all.size(); i++)
        if (g_all[i]->id == id) {
            delete g_all[i];
            g_all.erase(g_all.begin() + long(i));
            removed.emit(id);
            emit_closed(id, 3);
            break;
        }
    return sd_bus_reply_method_return(m, "");
}

int m_caps(sd_bus_message *m, void *, sd_bus_error *) {
    sd_bus_message *r = nullptr;
    sd_bus_message_new_method_return(m, &r);
    static const char *caps[] = {"body", "body-markup", "actions", "icon-static", "persistence", "inhibitions",
                                 "x-kde-display-appname", nullptr};
    sd_bus_message_append_strv(r, const_cast<char **>(caps));
    int rc = sd_bus_send(nullptr, r, nullptr);
    sd_bus_message_unref(r);
    return rc;
}
int m_info(sd_bus_message *m, void *, sd_bus_error *) {
    return sd_bus_reply_method_return(m, "ssss", "DelayOS Shell", "DelayOS", "0.1.0", "1.2");
}

int m_inhibit(sd_bus_message *m, void *, sd_bus_error *) {
    const char *app = "", *reason = "";
    sd_bus_message_read(m, "ss", &app, &reason);
    const char *sender = sd_bus_message_get_sender(m);
    Inhibition in{g_next_cookie++, sender ? sender : "", app ? app : "", reason ? reason : "", nullptr};
    if (sender) {
        std::string rule = std::string("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                                       "member='NameOwnerChanged',arg0='") + sender + "'";
        sd_bus_add_match_async(bus::session(), &in.watch, rule.c_str(), on_holder_gone, nullptr, nullptr);
    }
    g_inh.push_back(in);
    dnd_eval();
    return sd_bus_reply_method_return(m, "u", in.cookie);
}
int m_uninhibit(sd_bus_message *m, void *, sd_bus_error *) {
    uint32_t c = 0;
    sd_bus_message_read(m, "u", &c);
    for (size_t i = 0; i < g_inh.size(); i++) if (g_inh[i].cookie == c) { drop_inhibition(i); break; }
    return sd_bus_reply_method_return(m, "");
}
int p_inhibited(sd_bus *, const char *, const char *, const char *, sd_bus_message *r, void *, sd_bus_error *) {
    return sd_bus_message_append(r, "b", int(dnd()));
}

const sd_bus_vtable kVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", m_notify, 0),
    SD_BUS_METHOD("CloseNotification", "u", "", m_close, 0),
    SD_BUS_METHOD("GetCapabilities", "", "as", m_caps, 0),
    SD_BUS_METHOD("GetServerInformation", "", "ssss", m_info, 0),
    SD_BUS_METHOD("Inhibit", "ssa{sv}", "u", m_inhibit, 0),
    SD_BUS_METHOD("UnInhibit", "u", "", m_uninhibit, 0),
    SD_BUS_PROPERTY("Inhibited", "b", p_inhibited, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
    SD_BUS_SIGNAL("ActionInvoked", "us", 0),
    SD_BUS_SIGNAL("ActivationToken", "us", 0),
    SD_BUS_VTABLE_END,
};
}

void start() {
    sd_bus *b = bus::session();
    if (!b || g_vt) return;
    sd_bus_add_object_vtable(b, &g_vt, PATH, IFACE, kVtable, nullptr);
    // NT-01: the shell is the notification server. Replace whoever holds it (the QML shell is stopped in native mode).
    sd_bus_request_name_async(b, nullptr, IFACE, SD_BUS_NAME_REPLACE_EXISTING | SD_BUS_NAME_ALLOW_REPLACEMENT, nullptr, nullptr);
    tasks::changed.connect([] { fs_eval(); });   // a window going full screen or leaving it
    watch_rc();
    read_rc();
}

const std::vector<Note *> &all() { return g_all; }
Note *find(uint32_t id) {
    for (auto *n : g_all) if (n->id == id) return n;
    return nullptr;
}

void expire(uint32_t id) {
    Note *n = find(id);
    if (!n || n->expired) return;
    if (n->transient) {
        // transient notifications are not kept in the history
        g_all.erase(std::find(g_all.begin(), g_all.end(), n));
        delete n;
        removed.emit(id);
        emit_closed(id, 1);
        return;
    }
    n->expired = true;
    updated.emit(id);
    if (!n->resident && !n->has_default && n->actions.empty()) emit_closed(id, 1);
}

void dismiss(uint32_t id) {
    for (size_t i = 0; i < g_all.size(); i++)
        if (g_all[i]->id == id) {
            delete g_all[i];
            g_all.erase(g_all.begin() + long(i));
            removed.emit(id);
            emit_closed(id, 2);
            return;
        }
}

void invoke(uint32_t id, const std::string &key) {
    Note *n = find(id);
    if (!n) return;
    sd_bus_message *s = nullptr;
    // the signal goes to the app that sent the notification
    if (sd_bus_message_new_signal(bus::session(), &s, PATH, IFACE, "ActionInvoked") >= 0) {
        sd_bus_message_set_destination(s, n->sender.empty() ? nullptr : n->sender.c_str());
        sd_bus_message_append(s, "us", id, key.c_str());
        sd_bus_send(bus::session(), s, nullptr);
        sd_bus_message_unref(s);
    }
    if (!n->resident) dismiss(id);
}

void clear_all() {
    std::vector<Note *> v;
    v.swap(g_all);
    for (auto *n : v) {
        uint32_t id = n->id;
        delete n;
        removed.emit(id);
        emit_closed(id, 2);
    }
}

bool dnd_user() { return g_until > time(nullptr); }
bool dnd() { return dnd_user() || !g_inh.empty() || g_fs; }

void set_dnd(bool on) {
    if (on) {
        time_t t = time(nullptr) + 365 * 24 * 3600;
        tm lt;
        localtime_r(&t, &lt);
        char v[64];
        snprintf(v, sizeof v, "%d,%d,%d,%d,%d,%d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
        config::set("plasmanotifyrc", "DoNotDisturb", "Until", v);
        g_until = t;
    } else {
        config::set("plasmanotifyrc", "DoNotDisturb", "Until", "");
        g_until = 0;
        // NT-21: off also revokes the app inhibitions
        while (!g_inh.empty()) {
            if (g_inh.back().watch) sd_bus_slot_unref(g_inh.back().watch);
            g_inh.pop_back();
        }
    }
    dnd_eval();
}
}
