// 하는 일: files.h 구현. 클립보드는 S2 의 clip.cpp 와 따로 ext-data-control 장치를 하나 더 만들어 파일 URL 만 다루고
//          (프로토콜이 장치 여러 개를 허용해요), 끌어다 놓기는 코어 wl_data_device (v3, 동작 고르기) 를 써요.
//          파이프는 모두 이벤트 루프로 비동기로 읽어요. 실제 복사·이동은 kioclient (이름이 겹치면 KIO 가 물어봐요).
#include "desktop/files.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/log.h"
#include "core/loop.h"
#include "wl/protocols.h"
#include "wl/wl.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-client.h>
#if __has_include("ui/menu.h")
#include "ui/menu.h"
#define DS_HAVE_MENU 1
#endif

namespace ds::desktop::files {
namespace {
// ---------------------------------------------------------------- helpers
std::string home() { const char *h = getenv("HOME"); return h ? h : ""; }
std::string trash_dir() {
    const char *x = getenv("XDG_DATA_HOME");
    return (x && *x ? std::string(x) : home() + "/.local/share") + "/Trash";
}
std::string parent_of(const std::string &p) { size_t s = p.rfind('/'); return s == std::string::npos ? "" : s == 0 ? "/" : p.substr(0, s); }
bool exists(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }

std::string pct_decode(std::string_view s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit(uint8_t(s[i + 1])) && isxdigit(uint8_t(s[i + 2]))) {
            o += char(strtol(std::string(s.substr(i + 1, 2)).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}

// read a pipe to the end without blocking the loop
void read_all(int fd, std::function<void(std::string)> done) {
    auto *buf = new std::string;
    auto *id = new int(-1);
    *id = Loop::get().watch(fd, EPOLLIN, [fd, buf, id, done = std::move(done)](uint32_t) {
        char tmp[8192];
        for (;;) {
            ssize_t n = read(fd, tmp, sizeof tmp);
            if (n > 0) { if (buf->size() < (1u << 20)) buf->append(tmp, size_t(n)); continue; }
            if (n < 0 && errno == EAGAIN) return;
            break;
        }
        Loop::get().unwatch(*id);
        close(fd);
        std::string s = std::move(*buf);
        delete buf;
        delete id;
        done(std::move(s));
    });
}

std::vector<std::string> parse_uri_list(const std::string &s) {
    std::vector<std::string> v;
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find('\n', a);
        if (e == std::string::npos) e = s.size();
        std::string l = s.substr(a, e - a);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\0')) l.pop_back();
        if (!l.empty() && l[0] != '#') v.push_back(l);
        a = e + 1;
    }
    return v;
}

// ---------------------------------------------------------------- undo
struct Op {
    enum Kind { Rename, Trash, Created, Moved } k;
    std::vector<std::pair<std::string, std::string>> p;   // Rename/Moved: (old, new); Trash/Created: (path, "")
};
std::vector<Op> g_undo;
void push(Op op) {
    g_undo.push_back(std::move(op));
    if (g_undo.size() > 20) g_undo.erase(g_undo.begin());
}

// the trash entry of `path` deleted most recently (FreeDesktop trash spec: info/<name>.trashinfo, Path=%-encoded)
bool restore_from_trash(const std::string &path) {
    std::string t = trash_dir(), best;
    std::string best_date;
    DIR *d = opendir((t + "/info").c_str());
    if (!d) return false;
    while (dirent *e = readdir(d)) {
        size_t n = strlen(e->d_name);
        if (n < 11 || strcmp(e->d_name + n - 10, ".trashinfo")) continue;
        FILE *f = fopen((t + "/info/" + e->d_name).c_str(), "re");
        if (!f) continue;
        char line[4096];
        std::string p, date;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "Path=", 5)) p = pct_decode(line + 5);
            else if (!strncmp(line, "DeletionDate=", 13)) date = line + 13;
        }
        fclose(f);
        if (p == path && date >= best_date) { best_date = date; best.assign(e->d_name, n - 10); }
    }
    closedir(d);
    if (best.empty() || exists(path)) return false;
    if (rename((t + "/files/" + best).c_str(), path.c_str())) return false;
    unlink((t + "/info/" + best + ".trashinfo").c_str());
    return true;
}

// ---------------------------------------------------------------- clipboard (ext-data-control)
ext_data_control_device_v1 *g_dev;
struct SelOffer {
    ext_data_control_offer_v1 *o = nullptr;
    bool uri = false, kde_cut = false, gnome = false;
};
SelOffer *g_next;     // offer announced, not yet the selection
SelOffer *g_sel;      // the current selection's offer
ext_data_control_source_v1 *g_src;
std::string g_src_uris, g_src_plain, g_src_gnome;
bool g_src_cut = false;

void free_offer(SelOffer *s) { if (!s) return; if (s->o) ext_data_control_offer_v1_destroy(s->o); delete s; }

void so_offer(void *d, ext_data_control_offer_v1 *, const char *mime) {
    auto *s = static_cast<SelOffer *>(d);
    if (!strcmp(mime, "text/uri-list")) s->uri = true;
    else if (!strcmp(mime, "application/x-kde-cutselection")) s->kde_cut = true;
    else if (!strcmp(mime, "x-special/gnome-copied-files")) s->gnome = true;
}
const ext_data_control_offer_v1_listener so_l{so_offer};

void dc_offer(void *, ext_data_control_device_v1 *, ext_data_control_offer_v1 *o) {
    free_offer(g_next);
    g_next = new SelOffer;
    g_next->o = o;
    ext_data_control_offer_v1_add_listener(o, &so_l, g_next);
}
void dc_selection(void *, ext_data_control_device_v1 *, ext_data_control_offer_v1 *o) {
    free_offer(g_sel);
    g_sel = nullptr;
    if (g_next && g_next->o == o) { g_sel = g_next; g_next = nullptr; }
    else if (o) ext_data_control_offer_v1_destroy(o);
}
void dc_finished(void *, ext_data_control_device_v1 *d) { ext_data_control_device_v1_destroy(d); g_dev = nullptr; }
void dc_primary(void *, ext_data_control_device_v1 *, ext_data_control_offer_v1 *o) {
    if (g_next && g_next->o == o) { g_next->o = nullptr; delete g_next; g_next = nullptr; }
    if (o) ext_data_control_offer_v1_destroy(o);
}
const ext_data_control_device_v1_listener dc_l{dc_offer, dc_selection, dc_finished, dc_primary};

void src_send(void *, ext_data_control_source_v1 *, const char *mime, int32_t fd) {
    const std::string *s = !strcmp(mime, "text/uri-list") ? &g_src_uris
                         : !strcmp(mime, "x-special/gnome-copied-files") ? &g_src_gnome : &g_src_plain;
    static const std::string one = "1";
    if (!strcmp(mime, "application/x-kde-cutselection")) s = &one;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    size_t off = 0;
    while (off < s->size()) { ssize_t n = write(fd, s->data() + off, s->size() - off); if (n <= 0) break; off += size_t(n); }
    close(fd);
}
void src_cancelled(void *, ext_data_control_source_v1 *s) {
    ext_data_control_source_v1_destroy(s);
    if (s == g_src) g_src = nullptr;
}
const ext_data_control_source_v1_listener src_l{src_send, src_cancelled};

// ---------------------------------------------------------------- drag and drop (wl_data_device v3)
wl_registry *g_reg;
wl_data_device_manager *g_ddm;
wl_data_device *g_dd;
struct Target {
    Surface *s;
    std::string dir;                                                          // "" = a drop_uris target
    std::function<void(float, float, const std::vector<std::string> &)> dropped;
    std::function<bool(float, float, const std::vector<std::string> &)> uris; // drop_uris: the list itself
    std::function<bool(float, float)> motion;                                 // drop_uris: may it drop here?
};
uint32_t g_enter_serial;  // accept() during motion names the enter
bool g_accepting;         // what the offer was last told (only changes are sent)
std::vector<Target> g_targets;
struct DragOffer {
    wl_data_offer *o = nullptr;
    bool uri = false;
    uint32_t src_actions = 0, action = 0;
};
DragOffer *g_dnext;      // announced by data_offer, not yet entered
DragOffer *g_drag;       // the offer over one of our surfaces
DragOffer *g_asking;     // dropped, waiting for the Copy/Move/Link menu
int g_ask_timer = -1;
unsigned g_ask_gen = 0;  // which drop the pending menu belongs to (a pointer could be reused)
Surface *g_over;      // the target surface the drag is over (looked up again: g_targets may grow)
float g_dx = 0, g_dy = 0;

void free_drag(DragOffer *d) { if (!d) return; if (d->o) wl_data_offer_destroy(d->o); delete d; }

void do_offer(void *d, wl_data_offer *, const char *mime) { if (!strcmp(mime, "text/uri-list")) static_cast<DragOffer *>(d)->uri = true; }
void do_source_actions(void *d, wl_data_offer *, uint32_t a) { static_cast<DragOffer *>(d)->src_actions = a; }
void do_action(void *d, wl_data_offer *, uint32_t a) { static_cast<DragOffer *>(d)->action = a; }
const wl_data_offer_listener do_l{do_offer, do_source_actions, do_action};

Target *target_of(wl_surface *s) {
    for (auto &t : g_targets) if (t.s && t.s->wl() == s) return &t;
    return nullptr;
}

void dd_data_offer(void *, wl_data_device *, wl_data_offer *o) {
    free_drag(g_dnext);
    g_dnext = new DragOffer;
    g_dnext->o = o;
    wl_data_offer_add_listener(o, &do_l, g_dnext);
}
void dd_enter(void *, wl_data_device *, uint32_t serial, wl_surface *s, wl_fixed_t x, wl_fixed_t y, wl_data_offer *o) {
    if (g_drag && g_drag != g_asking) free_drag(g_drag);
    g_drag = nullptr;
    if (g_dnext && g_dnext->o == o) { g_drag = g_dnext; g_dnext = nullptr; }
    Target *tg = target_of(s);
    g_over = tg ? tg->s : nullptr;
    g_dx = float(wl_fixed_to_double(x)); g_dy = float(wl_fixed_to_double(y));
    if (!o) return;
    LOGD("dnd: enter target=%d offer=%p uri=%d", tg != nullptr, (void *)o, g_drag ? int(g_drag->uri) : -1);
    g_enter_serial = serial;
    g_accepting = false;
    if (tg && tg->uris && g_drag && g_drag->uri) {
        // the dock and others take a list of files to open: "copy" (the source keeps its files)
        g_accepting = !tg->motion || tg->motion(g_dx, g_dy);
        wl_data_offer_accept(o, serial, g_accepting ? "text/uri-list" : nullptr);
        wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    } else if (tg && g_drag && g_drag->uri) {
        wl_data_offer_accept(o, serial, "text/uri-list");
        wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE |
                                     WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK, WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK);
    } else {
        wl_data_offer_accept(o, serial, nullptr);
    }
}
void dd_leave(void *, wl_data_device *) {
    for (auto &t : g_targets) if (g_over && t.s == g_over && t.motion) t.motion(-1, -1);   // left: no hover any more
    if (g_drag && g_drag != g_asking) free_drag(g_drag);
    g_drag = nullptr;
    g_over = nullptr;
}
void dd_motion(void *, wl_data_device *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    g_dx = float(wl_fixed_to_double(x)); g_dy = float(wl_fixed_to_double(y));
    if (!g_drag || !g_drag->uri || !g_over) return;
    for (auto &t : g_targets)
        if (t.s == g_over && t.uris && t.motion) {
            bool ok = t.motion(g_dx, g_dy);
            if (ok != g_accepting) { g_accepting = ok; wl_data_offer_accept(g_drag->o, g_enter_serial, ok ? "text/uri-list" : nullptr); }
        }
}

// a name in dir that nothing has yet: "memo.txt" -> "memo (2).txt"
std::string free_name(const std::string &dir, const std::string &name) {
    struct stat st;
    if (lstat((dir + "/" + name).c_str(), &st) != 0) return name;
    size_t dot = name.rfind('.');
    if (dot == 0 || dot == std::string::npos) dot = name.size();
    for (int i = 2; i < 1000; i++) {
        std::string n = name.substr(0, dot) + " (" + std::to_string(i) + ")" + name.substr(dot);
        if (lstat((dir + "/" + n).c_str(), &st) != 0) return n;
    }
    return {};
}

// copy / move / link `uris` into dir (local sources already in dir are only placed, never copied onto themselves)
void transfer(const std::vector<std::string> &uris, const std::string &dir, uint32_t action,
              std::function<void(const std::vector<std::string> &)> placed) {
    std::vector<std::string> names, srcs;
    bool link = action == WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK;     // "Link here": symbolic links to local files
    Op op{action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE ? Op::Moved : Op::Created, {}};
    struct stat st;
    for (auto &u : uris) {
        std::string p = path_of(u), name = base_name(u);
        if (name.empty()) continue;
        if (link) {
            if (p.empty()) continue;
            // a link may sit beside its target, so a taken name gets a number instead of failing
            std::string n = free_name(dir, name);
            if (n.empty() || symlink(p.c_str(), (dir + "/" + n).c_str()) != 0) continue;
            names.push_back(n);
            op.p.push_back({dir + "/" + n, ""});
            continue;
        }
        names.push_back(name);
        if (!p.empty() && parent_of(p) == dir) continue;     // already here: just a new place
        srcs.push_back(p.empty() ? u : p);
        std::string dst = dir + "/" + name;
        // a taken name is settled by KIO's own overwrite question; whatever it ends as, undo must never take away
        // a file that was there before, so only new names are remembered
        if (lstat(dst.c_str(), &st) == 0) continue;
        if (op.k == Op::Moved && !p.empty()) op.p.push_back({p, dst});
        else op.p.push_back({dst, ""});
    }
    if (placed) placed(names);
    if (!link && !srcs.empty()) {
        std::vector<std::string> argv = {"kioclient", action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE ? "move" : "copy"};
        argv.insert(argv.end(), srcs.begin(), srcs.end());
        argv.push_back(dir);
        launch::run(argv);
    }
    if (!op.p.empty()) push(std::move(op));
}

void end_ask() {
    if (g_ask_timer >= 0) { Loop::get().cancel(g_ask_timer); g_ask_timer = -1; }
    if (g_asking) { if (g_asking == g_drag) g_drag = nullptr; free_drag(g_asking); g_asking = nullptr; }
}

// ---------------------------------------------------------------- dragging out (our own wl_data_source)
struct OwnDrag {
    wl_data_source *src = nullptr;
    wl_surface *icon = nullptr;
    wl_buffer *buf = nullptr;
    std::string uris, plain, dir;
    std::function<void(Surface *, float, float)> self;
    std::function<void()> ended;
};
OwnDrag *g_own;

void own_end(OwnDrag *o) {
    if (!o) return;
    if (g_own == o) g_own = nullptr;
    wl_data_source_destroy(o->src);
    if (o->icon) wl_surface_destroy(o->icon);
    if (o->buf) wl_buffer_destroy(o->buf);
    auto ended = std::move(o->ended);
    delete o;
    if (ended) ended();
}
void os_target(void *, wl_data_source *, const char *) {}
void os_send(void *p, wl_data_source *, const char *mime, int32_t fd) {
    auto *o = static_cast<OwnDrag *>(p);
    const std::string &s = !strcmp(mime, "text/uri-list") ? o->uris : o->plain;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    size_t off = 0;
    while (off < s.size()) { ssize_t n = write(fd, s.data() + off, s.size() - off); if (n <= 0) break; off += size_t(n); }
    close(fd);
}
void os_cancelled(void *p, wl_data_source *) { own_end(static_cast<OwnDrag *>(p)); }
void os_performed(void *, wl_data_source *) {}
void os_finished(void *p, wl_data_source *) { own_end(static_cast<OwnDrag *>(p)); }   // the target moves/copies itself
void os_action(void *, wl_data_source *, uint32_t) {}
const wl_data_source_listener os_l{os_target, os_send, os_cancelled, os_performed, os_finished, os_action};

// the drag image: a plain wl_surface with one shm buffer (drawn once; the compositor moves it with the pointer)
wl_buffer *icon_buffer(pixman_image_t *img, int size) {
    int stride = size * 4;
    size_t bytes = size_t(stride) * size_t(size);
    int fd = memfd_create("delay-drag", MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    if (ftruncate(fd, off_t(bytes)) < 0) { close(fd); return nullptr; }
    void *mem = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) { close(fd); return nullptr; }
    pixman_image_t *dst = pixman_image_create_bits(PIXMAN_a8r8g8b8, size, size, static_cast<uint32_t *>(mem), stride);
    int iw = pixman_image_get_width(img), ih = pixman_image_get_height(img);
    double k = std::min(double(size) / iw, double(size) / ih);
    if (std::fabs(k - 1) > 1e-3) {
        pixman_transform_t t;
        pixman_transform_init_scale(&t, pixman_double_to_fixed(1 / k), pixman_double_to_fixed(1 / k));
        pixman_image_set_transform(img, &t);
        pixman_image_set_filter(img, PIXMAN_FILTER_GOOD, nullptr, 0);
    }
    int w = int(iw * k), h = int(ih * k);
    // 70 % opacity, like a dragged Folder View icon
    pixman_color_t a{0, 0, 0, 0xB333};
    pixman_image_t *mask = pixman_image_create_solid_fill(&a);
    pixman_image_composite32(PIXMAN_OP_SRC, img, mask, dst, 0, 0, 0, 0, (size - w) / 2, (size - h) / 2, w, h);
    pixman_image_unref(mask);
    pixman_image_set_transform(img, nullptr);
    pixman_image_set_filter(img, PIXMAN_FILTER_NEAREST, nullptr, 0);
    pixman_image_unref(dst);
    munmap(mem, bytes);
    wl_shm_pool *pool = wl_shm_create_pool(Wl::get().shm, fd, int32_t(bytes));
    wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, size, size, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}

void dd_drop(void *, wl_data_device *) {
    DragOffer *d = g_drag;
    Target *t = nullptr;
    for (auto &tt : g_targets) if (g_over && tt.s == g_over) t = &tt;
    LOGD("dnd: drop offer=%p target=%d action=%u", (void *)d, t != nullptr, d ? d->action : 0);
    if (!d || !t || !d->uri) return;
    if (t->uris) {   // drop_uris: hand over the list; a place that takes nothing cancels the drag
        bool ok = !t->motion || t->motion(g_dx, g_dy);
        if (t->motion) t->motion(-1, -1);                       // the drag is over: no hover any more
        if (!ok) { free_drag(d); g_drag = nullptr; return; }
        int p[2];
        if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0) return;
        wl_data_offer_receive(d->o, "text/uri-list", p[1]);
        close(p[1]);
        wl_display_flush(Wl::get().display);
        g_drag = nullptr;
        float x = g_dx, y = g_dy;
        Surface *s = t->s;
        read_all(p[0], [d, x, y, s](std::string data) {
            Target *tt = nullptr;
            for (auto &q : g_targets) if (q.s == s) tt = &q;     // it may have gone meanwhile
            std::vector<std::string> uris = parse_uri_list(data);
            if (tt && tt->uris && !uris.empty()) tt->uris(x, y, uris);
            wl_data_offer_finish(d->o);
            free_drag(d);
            wl_display_flush(Wl::get().display);
        });
        return;
    }
    // our own icons dropped back on the desktop they came from: only a new place, no copy and no question
    if (g_own && !t->dir.empty() && t->dir == g_own->dir) {
        if (d->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)
            wl_data_offer_set_actions(d->o, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
        wl_data_offer_finish(d->o);
        if (g_own->self) g_own->self(t->s, g_dx, g_dy);
        free_drag(d);
        g_drag = nullptr;
        return;
    }
    int fds[2];
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0) return;
    wl_data_offer_receive(d->o, "text/uri-list", fds[1]);
    close(fds[1]);
    wl_display_flush(Wl::get().display);
    end_ask();
    g_asking = d;                      // keep it past leave until the action is known
    unsigned gen = ++g_ask_gen;
    float x = g_dx, y = g_dy;
    Surface *s = t->s;
    std::string dir = t->dir;
    auto dropped = t->dropped;
    read_all(fds[0], [d, gen, x, y, s, dir, dropped](std::string data) {
        if (!g_asking || g_ask_gen != gen) return;     // a newer drag replaced it
        std::vector<std::string> uris = parse_uri_list(data);
        auto finish = [d, gen, uris, x, y, dir, dropped](uint32_t a) {
            if (!g_asking || g_ask_gen != gen) return;
            // the final action may only be set after an "ask" drop; "link" is a copy to the source
            uint32_t fin = a == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE ? a : uint32_t(WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
            if (d->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK) wl_data_offer_set_actions(d->o, fin, fin);
            wl_data_offer_finish(d->o);
            wl_display_flush(Wl::get().display);
            transfer(uris, dir, a, [x, y, dropped](const std::vector<std::string> &n) { if (dropped) dropped(x, y, n); });
            end_ask();
        };
        if (uris.empty()) { end_ask(); return; }
        // KWin settles on "copy" when nothing is held and the source has no "ask" (Qt apps): only Shift (move) skips
        // the question; the file operation itself is ours (kioclient), so the protocol answer stays the chosen one
        if (d->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) { finish(d->action); return; }
#ifdef DS_HAVE_MENU
        // Folder View: dropping without Shift asks what to do
        bool local = false;
        for (auto &u : uris) local |= !path_of(u).empty();
        uint32_t ASK = WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK;
        std::vector<MenuItem> m = {
            {_("Copy Here"), "", false, false, true, false, {}, [finish] { finish(WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY); }},
            {_("Move Here"), "", false, false, true, false, {}, [finish] { finish(WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE); }},
            {_("Link Here"), "", false, false, local, false, {}, [finish, ASK] { finish(ASK); }},
            {"", "", false, false, true, true, {}, nullptr},
            {_("Cancel"), "", false, false, true, false, {}, [] { end_ask(); }},
        };
        menu::popup(s ? s->output() : nullptr, x, y, std::move(m));
        // a menu closed with Esc or a click outside never answers: give the drag back after a while
        g_ask_timer = Loop::get().after(30000, [] { g_ask_timer = -1; end_ask(); });
#else
        finish(WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
#endif
    });
}
// the ordinary clipboard also announces its offers on this device (data_offer, then selection): it is not
// ours to use (data-control reads the clipboard), so it is dropped here, once, and forgotten as g_dnext
void dd_selection(void *, wl_data_device *, wl_data_offer *o) {
    if (g_dnext && g_dnext->o == o) { delete g_dnext; g_dnext = nullptr; }
    if (o) wl_data_offer_destroy(o);
}
const wl_data_device_listener dd_l{dd_data_offer, dd_enter, dd_leave, dd_motion, dd_drop, dd_selection};

void reg_global(void *, wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (g_ddm || strcmp(iface, wl_data_device_manager_interface.name) || ver < 3) return;
    g_ddm = static_cast<wl_data_device_manager *>(wl_registry_bind(r, name, &wl_data_device_manager_interface, 3));
    LOGD("dnd: wl_data_device_manager v%u bound", ver);
    if (Wl::get().seat) {
        g_dd = wl_data_device_manager_get_data_device(g_ddm, Wl::get().seat);
        wl_data_device_add_listener(g_dd, &dd_l, nullptr);
    }
}
void reg_remove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener reg_l{reg_global, reg_remove};
} // namespace

// ---------------------------------------------------------------- public
std::string uri_of(const std::string &path) {
    static const char *hex = "0123456789ABCDEF";
    std::string o = "file://";
    for (unsigned char c : path) {
        if (isalnum(c) || strchr("/-._~!$&'()*+,;=:@", c)) o += char(c);
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}
std::string path_of(const std::string &uri) {
    if (uri.rfind("file://", 0)) return uri[0] == '/' ? uri : "";
    std::string_view r = std::string_view(uri).substr(7);
    if (!r.empty() && r[0] != '/') { size_t s = r.find('/'); if (s == std::string_view::npos) return ""; r = r.substr(s); }  // file://host/...
    return pct_decode(r);
}
std::string base_name(const std::string &u) {
    std::string p = path_of(u);
    if (p.empty()) {   // a remote URL: its last path segment
        std::string_view v = u;
        size_t q = v.find_first_of("?#");
        if (q != std::string_view::npos) v = v.substr(0, q);
        while (!v.empty() && v.back() == '/') v.remove_suffix(1);
        size_t k = v.find("://"), s = v.rfind('/');
        // "https://host" alone has no file name (the slash found is one of "://")
        if (k == std::string_view::npos || s == std::string_view::npos || s < k + 3 || s + 1 >= v.size()) return "";
        return pct_decode(v.substr(s + 1));
    }
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    size_t s = p.rfind('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

bool start_drag(Surface *origin, uint32_t serial, const std::vector<std::string> &paths, pixman_image_t *img, int lsize, int bs,
                int hx, int hy, std::function<void(Surface *, float, float)> self, std::function<void()> ended) {
    if (!g_dd || !origin || paths.empty()) return false;
    if (g_own) own_end(g_own);
    auto *o = new OwnDrag;
    for (auto &p : paths) { o->uris += uri_of(p) + "\r\n"; o->plain += (o->plain.empty() ? "" : "\n") + p; }
    o->dir = parent_of(paths[0]);
    o->self = std::move(self);
    o->ended = std::move(ended);
    o->src = wl_data_device_manager_create_data_source(g_ddm);
    wl_data_source_add_listener(o->src, &os_l, o);
    wl_data_source_offer(o->src, "text/uri-list");
    wl_data_source_offer(o->src, "text/plain;charset=utf-8");
    wl_data_source_offer(o->src, "text/plain");
    // Folder View offers copy, move and link: the target (Dolphin, an app, the dock) decides or asks
    wl_data_source_set_actions(o->src, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE |
                                           WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK);
    if (img && bs > 0 && lsize > 0) {
        int size = lsize * bs;                             // whole logical pixels at buffer scale bs
        if ((o->buf = icon_buffer(img, size))) {
            o->icon = wl_compositor_create_surface(Wl::get().compositor);
            wl_surface_set_buffer_scale(o->icon, bs);
        }
    }
    g_own = o;
    wl_data_device_start_drag(g_dd, o->src, origin->wl(), o->icon, serial);
    if (o->icon) {
        // the image hangs where it was grabbed (hotspot hx/hy, logical)
        if (Wl::get().compositor_version >= 5) { wl_surface_attach(o->icon, o->buf, 0, 0); wl_surface_offset(o->icon, -hx, -hy); }
        else wl_surface_attach(o->icon, o->buf, -hx, -hy);
        wl_surface_damage_buffer(o->icon, 0, 0, INT32_MAX, INT32_MAX);
        wl_surface_commit(o->icon);
    }
    wl_display_flush(Wl::get().display);
    return true;
}

void drag_forget() { if (g_own) { g_own->self = nullptr; g_own->ended = nullptr; } }

void init() {
    Wl &w = Wl::get();
    if (!w.display || !w.seat) return;
    if (!g_dev && w.data_control) {
        g_dev = ext_data_control_manager_v1_get_data_device(w.data_control, w.seat);
        ext_data_control_device_v1_add_listener(g_dev, &dc_l, nullptr);
    }
    if (!g_reg) {   // wl_data_device_manager is not one of the globals wl.cpp binds: a registry of our own
        g_reg = wl_display_get_registry(w.display);
        wl_registry_add_listener(g_reg, &reg_l, nullptr);
    }
    wl_display_flush(w.display);
}

bool can_paste() { return g_sel && g_sel->uri; }

void copy(const std::vector<std::string> &paths, bool cut) {
    Wl &w = Wl::get();
    if (!g_dev || paths.empty()) return;
    g_src_uris.clear(); g_src_plain.clear();
    g_src_gnome = cut ? "cut" : "copy";
    for (auto &p : paths) {
        g_src_uris += uri_of(p) + "\r\n";
        g_src_plain += (g_src_plain.empty() ? "" : "\n") + p;
        g_src_gnome += "\n" + uri_of(p);
    }
    g_src_cut = cut;
    if (g_src) ext_data_control_source_v1_destroy(g_src);
    g_src = ext_data_control_manager_v1_create_data_source(w.data_control);
    ext_data_control_source_v1_add_listener(g_src, &src_l, nullptr);
    for (const char *m : {"text/uri-list", "x-special/gnome-copied-files", "text/plain;charset=utf-8", "text/plain"})
        ext_data_control_source_v1_offer(g_src, m);
    if (cut) ext_data_control_source_v1_offer(g_src, "application/x-kde-cutselection");
    ext_data_control_device_v1_set_selection(g_dev, g_src);
    wl_display_flush(w.display);
}

void paste(const std::string &dir, std::function<void(const std::vector<std::string> &)> placed) {
    if (!can_paste()) return;
    SelOffer *s = g_sel;
    // cut: KDE marks it with x-kde-cutselection; GNOME (Nautilus) with a first line "cut" in gnome-copied-files
    auto go = [dir, placed](std::vector<std::string> uris, bool cut) {
        transfer(uris, dir, cut ? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE : WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, placed);
        if (cut && g_dev) { ext_data_control_device_v1_set_selection(g_dev, nullptr); wl_display_flush(Wl::get().display); }  // a cut pastes once
    };
    int fds[2];
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0) return;
    const char *mime = s->gnome && !s->kde_cut ? "x-special/gnome-copied-files" : "text/uri-list";
    ext_data_control_offer_v1_receive(s->o, mime, fds[1]);
    close(fds[1]);
    wl_display_flush(Wl::get().display);
    bool kde_cut = s->kde_cut, gnome = !strcmp(mime, "x-special/gnome-copied-files");
    read_all(fds[0], [go, kde_cut, gnome](std::string data) {
        bool cut = kde_cut;
        if (gnome) { size_t e = data.find('\n'); cut = data.compare(0, e, "cut") == 0; data = e == std::string::npos ? "" : data.substr(e + 1); }
        go(parse_uri_list(data), cut);
    });
}

bool can_undo() { return !g_undo.empty(); }
void undo() {
    if (g_undo.empty()) return;
    Op op = std::move(g_undo.back());
    g_undo.pop_back();
    switch (op.k) {
    case Op::Rename:
        for (auto &[from, to] : op.p) if (!exists(from)) rename(to.c_str(), from.c_str());
        break;
    case Op::Trash:
        for (auto &pp : op.p) restore_from_trash(pp.first);
        break;
    case Op::Created: {   // undo a copy: the copies go to the trash (never deleted outright)
        std::vector<std::string> argv = {"kioclient", "move"};
        for (auto &pp : op.p) if (exists(pp.first)) argv.push_back(pp.first);
        if (argv.size() > 2) { argv.push_back("trash:/"); launch::run(argv); }
        break;
    }
    case Op::Moved:
        for (auto &[from, to] : op.p) if (exists(to) && !exists(from)) launch::run({"kioclient", "move", to, parent_of(from)});
        break;
    }
}
void did_rename(const std::string &from, const std::string &to) { push({Op::Rename, {{from, to}}}); }
void did_trash(const std::string &path) { push({Op::Trash, {{path, ""}}}); }

void drop_target(Surface *s, std::string dir, std::function<void(float, float, const std::vector<std::string> &)> dropped) {
    init();
    drop_target_remove(s);
    g_targets.push_back({s, std::move(dir), std::move(dropped), nullptr, nullptr});
}
void drop_uris(Surface *s, std::function<bool(float, float, const std::vector<std::string> &)> dropped,
               std::function<bool(float, float)> motion) {
    init();
    drop_target_remove(s);
    g_targets.push_back({s, "", nullptr, std::move(dropped), std::move(motion)});
}
void drop_target_remove(Surface *s) {
    for (size_t i = 0; i < g_targets.size(); i++)
        if (g_targets[i].s == s) {
            if (g_over == s) g_over = nullptr;
            g_targets.erase(g_targets.begin() + long(i));
            return;
        }
}
}
