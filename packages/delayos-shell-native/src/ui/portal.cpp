// 하는 일: libdelayui 파일 선택 창 (ui/portal.h). 세션 버스 연결 하나를 앱 루프에 붙여 비동기로 써요.
// 부르는 곳: libdelayui 를 쓰는 앱.
#include "ui/portal.h"
#include "core/log.h"
#include "core/loop.h"
#include <cstdint>
#include <cstring>
#include <poll.h>
#include <sys/epoll.h>
#include <systemd/sd-bus.h>

namespace ds::ui::portal {
namespace {
sd_bus *g_bus = nullptr;
int g_watch = -1, g_timer = -1;
uint32_t g_ev = EPOLLIN;
uint64_t g_due = 0;
unsigned g_token = 0;

void pump();
void rearm() {
    int ev = sd_bus_get_events(g_bus);
    uint32_t e = 0;
    if (ev & POLLIN) e |= EPOLLIN;
    if (ev & POLLOUT) e |= EPOLLOUT;
    if (e != g_ev) { Loop::get().modify(g_watch, e); g_ev = e; }
    uint64_t usec;
    if (sd_bus_get_timeout(g_bus, &usec) < 0) usec = UINT64_MAX;
    if (g_timer >= 0 && usec == g_due) return;
    if (g_timer >= 0) { Loop::get().cancel(g_timer); g_timer = -1; }
    g_due = usec;
    if (usec != UINT64_MAX) {
        uint64_t now = Loop::now_us();
        int ms = usec > now ? int((usec - now) / 1000) + 1 : 0;
        g_timer = Loop::get().after(ms, [] { g_timer = -1; g_due = 0; pump(); });
    }
}
void pump() {
    while (sd_bus_process(g_bus, nullptr) > 0) {}
    rearm();
}
bool connect() {
    if (g_bus) return true;
    if (sd_bus_open_user(&g_bus) < 0) { g_bus = nullptr; LOGE("portal: no session bus"); return false; }
    g_watch = Loop::get().watch(sd_bus_get_fd(g_bus), EPOLLIN, [](uint32_t) { pump(); });
    Loop::get().before_sleep([] { if (g_bus) { sd_bus_flush(g_bus); rearm(); } });
    return true;
}

struct Pending {
    std::function<void(std::vector<std::string>)> done;
    sd_bus_slot *sig = nullptr, *call = nullptr;
    bool finished = false;
};
void finish(Pending *p, std::vector<std::string> uris) {
    if (p->finished) return;
    p->finished = true;
    auto d = std::move(p->done);
    // slots go after this callback returns (sd-bus may still be inside one of them)
    Loop::get().defer([p] {
        if (p->sig) sd_bus_slot_unref(p->sig);
        if (p->call) sd_bus_slot_unref(p->call);
        delete p;
    });
    if (d) d(std::move(uris));
}

int on_response(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *p = static_cast<Pending *>(ud);
    uint32_t resp = 2;
    std::vector<std::string> uris;
    if (sd_bus_message_read(m, "u", &resp) >= 0 && resp == 0 && sd_bus_message_enter_container(m, 'a', "{sv}") > 0) {
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *key = nullptr;
            sd_bus_message_read(m, "s", &key);
            if (key && !strcmp(key, "uris") && sd_bus_message_enter_container(m, 'v', "as") > 0) {
                char **v = nullptr;
                if (sd_bus_message_read_strv(m, &v) >= 0 && v) {
                    for (char **i = v; *i; i++) { uris.emplace_back(*i); free(*i); }
                    free(v);
                }
                sd_bus_message_exit_container(m);
            } else sd_bus_message_skip(m, "v");
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
    }
    finish(p, std::move(uris));
    return 0;
}

int on_reply(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *p = static_cast<Pending *>(ud);
    if (sd_bus_message_is_method_error(m, nullptr)) {
        LOGE("portal: FileChooser failed: %s", sd_bus_message_get_error(m) ? sd_bus_message_get_error(m)->message : "?");
        finish(p, {});
    }
    return 0;
}

void add_str(sd_bus_message *m, const char *k, const std::string &v) {
    sd_bus_message_append(m, "{sv}", k, "s", v.c_str());
}
void add_bool(sd_bus_message *m, const char *k, bool v) {
    sd_bus_message_append(m, "{sv}", k, "b", int(v));
}
} // namespace

void choose_file(const ChooserOptions &o, std::function<void(std::vector<std::string>)> done) {
    if (!connect()) { if (done) done({}); return; }
    auto *p = new Pending;
    p->done = std::move(done);
    // the request object path is known before the call (handle_token): subscribe first, so the answer
    // can never come before the match exists
    const char *uniq = nullptr;
    sd_bus_get_unique_name(g_bus, &uniq);
    std::string sender = uniq ? uniq + 1 : "";
    for (auto &ch : sender) if (ch == '.') ch = '_';
    std::string token = "delayui" + std::to_string(++g_token);
    std::string path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    sd_bus_match_signal(g_bus, &p->sig, "org.freedesktop.portal.Desktop", path.c_str(), "org.freedesktop.portal.Request",
                        "Response", on_response, p);

    sd_bus_message *m = nullptr;
    if (sd_bus_message_new_method_call(g_bus, &m, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                       "org.freedesktop.portal.FileChooser", o.save ? "SaveFile" : "OpenFile") < 0) {
        finish(p, {});
        return;
    }
    sd_bus_message_append(m, "ss", "", o.title.c_str());
    sd_bus_message_open_container(m, 'a', "{sv}");
    add_str(m, "handle_token", token);
    add_bool(m, "modal", true);
    if (!o.save) { add_bool(m, "multiple", o.multiple); add_bool(m, "directory", o.directory); }
    if (o.save && !o.current_name.empty()) add_str(m, "current_name", o.current_name);
    if (!o.current_folder.empty()) {
        sd_bus_message_open_container(m, 'e', "sv");
        sd_bus_message_append(m, "s", "current_folder");
        sd_bus_message_open_container(m, 'v', "ay");
        sd_bus_message_append_array(m, 'y', o.current_folder.c_str(), o.current_folder.size() + 1);
        sd_bus_message_close_container(m);
        sd_bus_message_close_container(m);
    }
    if (!o.filters.empty()) {
        sd_bus_message_open_container(m, 'e', "sv");
        sd_bus_message_append(m, "s", "filters");
        sd_bus_message_open_container(m, 'v', "a(sa(us))");
        sd_bus_message_open_container(m, 'a', "(sa(us))");
        for (auto &f : o.filters) {
            sd_bus_message_open_container(m, 'r', "sa(us)");
            sd_bus_message_append(m, "s", f.name.c_str());
            sd_bus_message_open_container(m, 'a', "(us)");
            for (auto &pat : f.patterns) sd_bus_message_append(m, "(us)", 0u, pat.c_str());
            sd_bus_message_close_container(m);
            sd_bus_message_close_container(m);
        }
        sd_bus_message_close_container(m);
        sd_bus_message_close_container(m);
        sd_bus_message_close_container(m);
    }
    sd_bus_message_close_container(m);
    // the dialog may stay open for minutes: no method timeout (the answer is the Response signal anyway)
    int r = sd_bus_call_async(g_bus, &p->call, m, on_reply, p, 24ULL * 3600 * 1000000);
    sd_bus_message_unref(m);
    if (r < 0) { LOGE("portal: call failed (%d)", r); finish(p, {}); return; }
    pump();
}

std::string uri_to_path(const std::string &uri) {
    if (uri.rfind("file://", 0) != 0) return uri.empty() || uri[0] != '/' ? std::string() : uri;
    size_t a = 7;
    if (uri.compare(7, 9, "localhost") == 0) a = 16;
    std::string out;
    for (size_t i = a; i < uri.size(); i++) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
            int h = hex(uri[i + 1]), l = hex(uri[i + 2]);
            if (h >= 0 && l >= 0) { out += char(h * 16 + l); i += 2; continue; }
        }
        out += uri[i];
    }
    return out;
}
} // namespace ds::ui::portal
