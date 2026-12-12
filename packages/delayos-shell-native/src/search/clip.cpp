// 하는 일: clip.h 구현. 자체 wl_registry 로 zwlr_data_control_manager_v1 을 묶어요 (S1 의 wl.cpp 는 건드리지 않음).
//          받은 글자는 파이프를 이벤트 루프로 비동기로 읽고, 기록은 ~/.local/share/delayos/clipboard 에 2 초 뒤 한 번 저장해요.
#include "search/clip.h"
#include "core/log.h"
#include "core/loop.h"
#include "wl/wl.h"
#include "search/wlr-data-control-unstable-v1-client-protocol.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ds::clip {
Signal<> changed;
namespace {
constexpr size_t kMax = 30;              // history length (Klipper default 20; starred items do not count)
constexpr size_t kMaxBytes = 256 * 1024; // longer copies are kept cut (the cards show 300 chars)

zwlr_data_control_manager_v1 *g_mgr;
zwlr_data_control_device_v1 *g_dev;
std::vector<Item> g_items;
bool g_loaded = false;
int g_save_timer = -1;

struct Offer {
    zwlr_data_control_offer_v1 *o;
    std::string mime;                     // best text type seen
    bool secret = false;
};
Offer *g_pending;                        // offer of the next selection event
// our own source
zwlr_data_control_source_v1 *g_src;
std::string g_src_text;
bool g_own = false;                     // the next selection event is the one set_text made

std::string store_path() {
    const char *x = getenv("XDG_DATA_HOME");
    std::string base = x && *x ? x : std::string(getenv("HOME") ? getenv("HOME") : "/tmp") + "/.local/share";
    return base + "/delayos/clipboard";
}

// file: records "S\t" or "-\t" + text with \n escaped as \x1e (U+001E never appears in copied text)
void load() {
    if (g_loaded) return;
    g_loaded = true;
    FILE *f = fopen(store_path().c_str(), "re");
    if (!f) return;
    char *line = nullptr;
    size_t cap = 0;
    ssize_t n;
    while ((n = getline(&line, &cap, f)) > 0 && g_items.size() < kMax * 2) {
        if (n < 3 || line[1] != '\t') continue;
        std::string t(line + 2, size_t(n - 2));
        if (!t.empty() && t.back() == '\n') t.pop_back();
        for (auto &c : t) if (c == '\x1e') c = '\n';
        g_items.push_back({std::move(t), line[0] == 'S'});
    }
    free(line);
    fclose(f);
}

void save_now() {
    g_save_timer = -1;
    std::string p = store_path();
    std::string dir = p.substr(0, p.rfind('/'));
    mkdir(dir.c_str(), 0700);
    std::string tmp = p + ".new";
    FILE *f = fopen(tmp.c_str(), "we");
    if (!f) return;
    fchmod(fileno(f), 0600);
    for (auto &it : g_items) {
        std::string t = it.text;
        for (auto &c : t) if (c == '\n') c = '\x1e';
        fprintf(f, "%c\t%s\n", it.starred ? 'S' : '-', t.c_str());
    }
    fclose(f);
    rename(tmp.c_str(), p.c_str());
}
void save_later() {
    if (g_save_timer < 0) g_save_timer = Loop::get().after(2000, save_now);
}

void add(std::string t) {
    load();
    if (t.empty()) return;
    bool star = false;
    for (size_t i = 0; i < g_items.size(); i++)
        if (g_items[i].text == t) { star = g_items[i].starred; g_items.erase(g_items.begin() + long(i)); break; }
    g_items.insert(g_items.begin(), {std::move(t), star});
    size_t plain = 0;
    for (size_t i = 0; i < g_items.size();) {
        if (!g_items[i].starred && ++plain > kMax) g_items.erase(g_items.begin() + long(i));
        else i++;
    }
    save_later();
    changed.emit();
}

// ---- reading an offer
void read_offer(Offer *of) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0) { zwlr_data_control_offer_v1_destroy(of->o); delete of; return; }
    zwlr_data_control_offer_v1_receive(of->o, of->mime.c_str(), fds[1]);
    close(fds[1]);
    zwlr_data_control_offer_v1_destroy(of->o);
    delete of;
    wl_display_flush(Wl::get().display);
    auto *buf = new std::string;
    int rfd = fds[0];
    auto *id = new int(-1);
    *id = Loop::get().watch(rfd, EPOLLIN, [rfd, buf, id](uint32_t) {
        char tmp[16384];
        for (;;) {
            ssize_t n = read(rfd, tmp, sizeof tmp);
            if (n > 0) { if (buf->size() < kMaxBytes) buf->append(tmp, size_t(n)); continue; }
            if (n < 0 && errno == EAGAIN) return;
            break;
        }
        Loop::get().unwatch(*id);
        close(rfd);
        std::string t = std::move(*buf);
        delete buf;
        delete id;
        if (t.size() > kMaxBytes) t.resize(kMaxBytes);
        // whitespace-only copies are not kept (Klipper IgnoreWhitespace... default keeps them; we drop them)
        if (t.find_first_not_of(" \t\r\n") != std::string::npos) add(std::move(t));
    });
}

int mime_rank(const char *m) {
    if (!strcmp(m, "text/plain;charset=utf-8")) return 4;
    if (!strcmp(m, "UTF8_STRING")) return 3;
    if (!strcmp(m, "text/plain")) return 2;
    if (!strcmp(m, "STRING") || !strcmp(m, "TEXT")) return 1;
    return 0;
}
void o_offer(void *d, zwlr_data_control_offer_v1 *, const char *mime) {
    auto *of = static_cast<Offer *>(d);
    if (!strcmp(mime, "x-kde-passwordManagerHint")) { of->secret = true; return; }
    int r = mime_rank(mime);
    if (r && (of->mime.empty() || r > mime_rank(of->mime.c_str()))) of->mime = mime;
}
const zwlr_data_control_offer_v1_listener offer_l{o_offer};

void d_offer(void *, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *o) {
    auto *of = new Offer;
    of->o = o;
    zwlr_data_control_offer_v1_add_listener(o, &offer_l, of);
    g_pending = of;
}
void d_selection(void *, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *o) {
    Offer *of = g_pending && g_pending->o == o ? g_pending : nullptr;
    g_pending = nullptr;
    if (!o) return;
    if (!of) { zwlr_data_control_offer_v1_destroy(o); return; }
    if (g_own) {   // our own selection (set_text): already in the history
        g_own = false;
        zwlr_data_control_offer_v1_destroy(o);
        delete of;
        return;
    }
    if (of->mime.empty() || of->secret) { zwlr_data_control_offer_v1_destroy(o); delete of; return; }
    read_offer(of);
}
void d_finished(void *, zwlr_data_control_device_v1 *dev) {
    zwlr_data_control_device_v1_destroy(dev);
    g_dev = nullptr;
}
void d_primary(void *, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *o) {
    if (g_pending && g_pending->o == o) { delete g_pending; g_pending = nullptr; }
    if (o) zwlr_data_control_offer_v1_destroy(o);
}
const zwlr_data_control_device_v1_listener dev_l{d_offer, d_selection, d_finished, d_primary};

// ---- our source
void s_send(void *, zwlr_data_control_source_v1 *, const char *, int32_t fd) {
    // small texts fit the pipe buffer; a long one is written blocking but bounded (256 KiB)
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    size_t off = 0;
    while (off < g_src_text.size()) {
        ssize_t n = write(fd, g_src_text.data() + off, g_src_text.size() - off);
        if (n <= 0) break;
        off += size_t(n);
    }
    close(fd);
}
void s_cancelled(void *, zwlr_data_control_source_v1 *s) {
    zwlr_data_control_source_v1_destroy(s);
    if (s == g_src) { g_src = nullptr; g_src_text.clear(); g_src_text.shrink_to_fit(); }
}
const zwlr_data_control_source_v1_listener src_l{s_send, s_cancelled};

void reg_global(void *, wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, zwlr_data_control_manager_v1_interface.name))
        g_mgr = static_cast<zwlr_data_control_manager_v1 *>(wl_registry_bind(r, name, &zwlr_data_control_manager_v1_interface, ver < 2 ? ver : 2));
}
void reg_remove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener reg_l{reg_global, reg_remove};
} // namespace

bool init() {
    Wl &w = Wl::get();
    if (g_mgr || !w.display || !w.seat) return g_mgr != nullptr;
    wl_registry *r = wl_display_get_registry(w.display);
    wl_registry_add_listener(r, &reg_l, nullptr);
    wl_display_roundtrip(w.display);
    wl_registry_destroy(r);
    if (!g_mgr) { LOGD("no wlr data-control: clipboard history off"); return false; }
    g_dev = zwlr_data_control_manager_v1_get_data_device(g_mgr, w.seat);
    zwlr_data_control_device_v1_add_listener(g_dev, &dev_l, nullptr);
    return true;
}

bool available() { return g_dev != nullptr; }

bool set_text(std::string_view s) {
    if (!g_dev) return false;
    if (g_src) zwlr_data_control_source_v1_destroy(g_src);
    g_src = zwlr_data_control_manager_v1_create_data_source(g_mgr);
    g_src_text.assign(s);
    zwlr_data_control_source_v1_add_listener(g_src, &src_l, nullptr);
    for (const char *m : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"})
        zwlr_data_control_source_v1_offer(g_src, m);
    zwlr_data_control_device_v1_set_selection(g_dev, g_src);
    g_own = true;
    wl_display_flush(Wl::get().display);
    add(std::string(s));
    return true;
}

const std::vector<Item> &history() { load(); return g_items; }
void pick(size_t i) { load(); if (i < g_items.size()) { std::string t = g_items[i].text; set_text(t); } }
void remove(size_t i) { load(); if (i < g_items.size()) { g_items.erase(g_items.begin() + long(i)); save_later(); changed.emit(); } }
void toggle_star(size_t i) { load(); if (i < g_items.size()) { g_items[i].starred = !g_items[i].starred; save_later(); changed.emit(); } }
void clear() {
    load();
    for (size_t i = 0; i < g_items.size();) { if (g_items[i].starred) i++; else g_items.erase(g_items.begin() + long(i)); }
    save_later();
    changed.emit();
}
} // namespace ds::clip
