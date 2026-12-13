// 하는 일: 앱(libdelayui)의 클립보드와 끌어서 놓기(wl_data_device). 복사한 글자를 갖고 있다가 다른 앱이 달라고 하면
//          보내 주고, 붙여 넣을 때는 현재 선택을 비동기로 읽어요. 끌어 놓기는 받는 쪽(창의 drop_* 함수)과 보내는 쪽 둘 다요.
// 부르는 곳: wl/wl.cpp (Wl::connect 가 앱일 때 data_init), ui/window.cpp, ui/edit.cpp.
#include "wl/wl.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/surface.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

namespace ds {
namespace {
struct Offer {
    wl_data_offer *o = nullptr;
    std::vector<std::string> mimes;
};
std::vector<Offer> g_offers;           // offers announced but not yet placed (selection or drag)
Offer g_sel;                           // current selection (clipboard)
Offer g_drag;                          // offer of the drag over one of our surfaces
Surface *g_drag_s = nullptr;
uint32_t g_drag_serial = 0;
float g_dx = 0, g_dy = 0;
bool g_drag_ok = false;

wl_data_source *g_clip_src = nullptr;
std::string g_clip_text;                                       // the text item (own paste without a round trip)
std::vector<std::pair<std::string, std::string>> g_clip_items;  // mime -> data
bool g_clip_pending = false;                                   // set before the first serial: set at the next one
wl_data_source *g_drag_src = nullptr;
std::vector<std::pair<std::string, std::string>> g_drag_items;
std::function<void(bool)> g_drag_done;

const char *const kText[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"};

Offer *find(wl_data_offer *o) {
    for (auto &x : g_offers) if (x.o == o) return &x;
    return nullptr;
}
Offer take(wl_data_offer *o) {
    for (size_t i = 0; i < g_offers.size(); i++)
        if (g_offers[i].o == o) { Offer r = std::move(g_offers[i]); g_offers.erase(g_offers.begin() + long(i)); return r; }
    return Offer{o, {}};
}
void forget(Offer &x) {
    if (x.o) wl_data_offer_destroy(x.o);
    x.o = nullptr;
    x.mimes.clear();
}

// read everything from fd without blocking the loop; cb gets the bytes at EOF
void read_all(int fd, std::function<void(const std::string &)> cb) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    auto *buf = new std::string;
    auto *id = new int(-1);
    *id = Loop::get().watch(fd, EPOLLIN, [fd, buf, id, cb](uint32_t) {
        char tmp[16384];
        for (;;) {
            ssize_t n = read(fd, tmp, sizeof tmp);
            if (n > 0) { buf->append(tmp, size_t(n)); if (buf->size() > (64u << 20)) n = 0; else continue; }
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
            Loop::get().unwatch(*id);
            close(fd);
            std::string s = std::move(*buf);
            delete buf;
            delete id;
            cb(s);
            return;
        }
    });
}

void write_all(int fd, const std::string &s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = write(fd, s.data() + off, s.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        off += size_t(n);
    }
    close(fd);
}

void receive(wl_data_offer *o, const std::string &mime, std::function<void(const std::string &)> cb) {
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) { cb({}); return; }
    wl_data_offer_receive(o, mime.c_str(), p[1]);
    close(p[1]);
    wl_display_flush(Wl::get().display);
    read_all(p[0], std::move(cb));
}

// ---- offers
void of_offer(void *, wl_data_offer *o, const char *mime) { if (Offer *x = find(o)) x->mimes.emplace_back(mime); }
void of_source_actions(void *, wl_data_offer *, uint32_t) {}
void of_action(void *, wl_data_offer *, uint32_t) {}
const wl_data_offer_listener offer_l = {of_offer, of_source_actions, of_action};

// ---- device
void dd_offer(void *, wl_data_device *, wl_data_offer *o) {
    wl_data_offer_add_listener(o, &offer_l, nullptr);
    g_offers.push_back(Offer{o, {}});
}
void accept_now() {
    const char *m = g_drag_ok && g_drag_s && !g_drag_s->drop_mime.empty() ? g_drag_s->drop_mime.c_str() : nullptr;
    wl_data_offer_accept(g_drag.o, g_drag_serial, m);
}
void dd_enter(void *, wl_data_device *, uint32_t serial, wl_surface *s, wl_fixed_t x, wl_fixed_t y, wl_data_offer *o) {
    forget(g_drag);
    if (!o) return;   // a drag of another client without data for us (or our own surface-local drag)
    g_drag = take(o);
    g_drag_serial = serial;
    g_drag_s = s ? static_cast<Surface *>(wl_surface_get_user_data(s)) : nullptr;
    g_dx = float(wl_fixed_to_double(x));
    g_dy = float(wl_fixed_to_double(y));
    g_drag_ok = false;
    if (g_drag_s) {
        g_drag_s->drop_mime = g_drag.mimes.empty() ? std::string() : g_drag.mimes.front();
        g_drag_ok = g_drag_s->drop_enter(g_dx, g_dy, g_drag.mimes);
    }
    if (wl_data_offer_get_version(g_drag.o) >= 3)
        wl_data_offer_set_actions(g_drag.o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE,
                                  WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    accept_now();
}
void dd_leave(void *, wl_data_device *) {
    if (g_drag_s) g_drag_s->drop_leave();
    g_drag_s = nullptr;
    forget(g_drag);
}
void dd_motion(void *, wl_data_device *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    g_dx = float(wl_fixed_to_double(x));
    g_dy = float(wl_fixed_to_double(y));
    if (!g_drag_s || !g_drag.o) return;
    bool ok = g_drag_s->drop_motion(g_dx, g_dy);
    if (ok != g_drag_ok) { g_drag_ok = ok; accept_now(); }
}
void dd_drop(void *, wl_data_device *) {
    Surface *s = g_drag_s;
    Offer o = g_drag;
    g_drag = Offer{};
    g_drag_s = nullptr;
    if (!s || !o.o || !g_drag_ok || s->drop_mime.empty()) {
        if (s) s->drop_leave();
        forget(o);
        return;
    }
    std::string mime = s->drop_mime;
    float x = g_dx, y = g_dy;
    wl_data_offer *wo = o.o;
    receive(wo, mime, [s, mime, x, y, wo](const std::string &data) {
        if (wl_data_offer_get_version(wo) >= 3) wl_data_offer_finish(wo);
        wl_data_offer_destroy(wo);
        // the surface may be gone by now only when its window closed during the transfer: Window keeps itself
        // alive while a drop reads (Window::dropping_)
        s->drop(mime, data, x, y);
        s->drop_leave();
    });
}
void dd_selection(void *, wl_data_device *, wl_data_offer *o) {
    forget(g_sel);
    if (o) g_sel = take(o);
}
const wl_data_device_listener dev_l = {dd_offer, dd_enter, dd_leave, dd_motion, dd_drop, dd_selection};

// ---- our sources
void src_target(void *, wl_data_source *, const char *) {}
void src_send(void *, wl_data_source *s, const char *mime, int32_t fd) {
    if (s == g_clip_src) {
        for (auto &it : g_clip_items) if (it.first == mime) { write_all(fd, it.second); return; }
        write_all(fd, g_clip_text);   // one of the plain-text names
        return;
    }
    if (s == g_drag_src) {
        for (auto &it : g_drag_items) if (it.first == mime) { write_all(fd, it.second); return; }
    }
    close(fd);
}
void src_cancelled(void *, wl_data_source *s) {
    if (s == g_clip_src) {
        g_clip_src = nullptr;
        g_clip_text.clear();
        g_clip_items.clear();
        g_clip_pending = false;
        if (Wl::get().on_clipboard_lost) Wl::get().on_clipboard_lost();
    }
    if (s == g_drag_src) {
        g_drag_src = nullptr;
        g_drag_items.clear();
        if (auto f = std::move(g_drag_done)) f(false);
    }
    wl_data_source_destroy(s);
}
void src_dnd_drop_performed(void *, wl_data_source *) {}
void src_dnd_finished(void *, wl_data_source *s) {
    if (s != g_drag_src) return;
    g_drag_src = nullptr;
    g_drag_items.clear();
    wl_data_source_destroy(s);
    if (auto f = std::move(g_drag_done)) f(true);
}
void src_action(void *, wl_data_source *, uint32_t) {}
const wl_data_source_listener src_l = {src_target, src_send, src_cancelled, src_dnd_drop_performed, src_dnd_finished, src_action};
} // namespace

void Wl::data_init() {
    if (data_dev || !data_mgr || !seat) return;
    data_dev = wl_data_device_manager_get_data_device(data_mgr, seat);
    wl_data_device_add_listener(data_dev, &dev_l, nullptr);
}

void Wl::set_clipboard(const std::string &text) { set_clipboard_items({{"text/plain;charset=utf-8", text}}); }

void Wl::set_clipboard_items(std::vector<std::pair<std::string, std::string>> items) {
    data_init();
    if (!data_dev) return;
    if (g_clip_src) wl_data_source_destroy(g_clip_src);   // replaced by our own: not "lost"
    g_clip_src = wl_data_device_manager_create_data_source(data_mgr);
    wl_data_source_add_listener(g_clip_src, &src_l, nullptr);
    g_clip_text.clear();
    bool text = false;
    for (auto &it : items) {
        if (it.first.rfind("text/plain", 0) == 0) { g_clip_text = it.second; text = true; continue; }
        wl_data_source_offer(g_clip_src, it.first.c_str());
    }
    if (text) for (const char *m : kText) wl_data_source_offer(g_clip_src, m);
    g_clip_items = std::move(items);
    g_clip_pending = last_serial == 0;
    if (!g_clip_pending) wl_data_device_set_selection(data_dev, g_clip_src, last_serial);
    wl_display_flush(display);
}

void Wl::clipboard_retry() {
    if (!g_clip_pending || !g_clip_src || !data_dev) return;
    g_clip_pending = false;
    wl_data_device_set_selection(data_dev, g_clip_src, last_serial);
}

bool Wl::owns_clipboard() const { return g_clip_src != nullptr; }

std::vector<std::string> Wl::clipboard_mimes() const {
    if (!g_clip_src) return g_sel.mimes;
    std::vector<std::string> r;
    for (auto &it : g_clip_items) r.push_back(it.first);
    return r;
}

void Wl::paste_mime(std::vector<std::string> mimes, std::function<void(const std::string &, const std::string &)> cb) {
    if (g_clip_src) {
        for (auto &want : mimes) {
            for (auto &it : g_clip_items) if (it.first == want) { cb(it.first, it.second); return; }
            if (want.rfind("text/plain", 0) == 0 && !g_clip_text.empty()) { cb(want, g_clip_text); return; }
        }
        cb({}, {});
        return;
    }
    for (auto &want : mimes)
        for (auto &m : g_sel.mimes)
            if (m == want && g_sel.o) {
                std::string mm = m;
                receive(g_sel.o, mm, [cb, mm](const std::string &d) { cb(mm, d); });
                return;
            }
    cb({}, {});
}

bool Wl::can_paste() const {
    if (g_clip_src) return true;
    for (auto &m : g_sel.mimes)
        for (const char *t : kText) if (m == t) return true;
    return false;
}

void Wl::paste(std::function<void(const std::string &)> cb) {
    if (g_clip_src) { cb(g_clip_text); return; }   // our own selection: no round trip through the compositor
    if (!g_sel.o) { cb({}); return; }
    for (const char *t : kText)
        for (auto &m : g_sel.mimes)
            if (m == t) { receive(g_sel.o, m, std::move(cb)); return; }
    cb({});
}

void Wl::start_drag(Surface *origin, std::vector<std::pair<std::string, std::string>> items, std::function<void(bool)> done) {
    data_init();
    if (!data_dev || !origin || !origin->wl() || items.empty()) { if (done) done(false); return; }
    if (g_drag_src) { wl_data_source_destroy(g_drag_src); if (auto f = std::move(g_drag_done)) f(false); }
    g_drag_src = wl_data_device_manager_create_data_source(data_mgr);
    wl_data_source_add_listener(g_drag_src, &src_l, nullptr);
    for (auto &it : items) wl_data_source_offer(g_drag_src, it.first.c_str());
    if (wl_data_source_get_version(g_drag_src) >= 3)
        wl_data_source_set_actions(g_drag_src, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    g_drag_items = std::move(items);
    g_drag_done = std::move(done);
    wl_data_device_start_drag(data_dev, g_drag_src, origin->wl(), nullptr, last_serial);
    wl_display_flush(display);
}

} // namespace ds
