// 하는 일: 시스템 트레이 (StatusNotifierItem 호스트). kded 의 StatusNotifierWatcher 에 호스트로 등록하고, 앱 아이콘을
//          바 오른쪽 그룹 맨 앞(300..)에 그려요. X11 트레이 앱은 xembedsniproxy 가 SNI 로 바꿔 줘서 똑같이 보여요.
//          왼쪽 클릭 Activate (메뉴뿐인 앱은 메뉴), 가운데 SecondaryActivate, 오른쪽 메뉴(com.canonical.dbusmenu → S3 메뉴),
//          휠 Scroll. 아이콘이 바뀌면 신호로만 다시 읽어요 (주기 질의 없음). 상태가 Passive 인 항목은 숨겨요.
// 부르는 곳: bar (StatusReg 슬롯 300..315: 칸마다 보이는 트레이 항목 하나), s3::boot (start).
#include "bar/bar.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "power/menu.h"
#include "session/kit.h"
#include "wl/wl.h"
#include <arpa/inet.h>
#include <cstring>
#include <linux/input-event-codes.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace ds::s3 {
void boot();
namespace sni {
namespace {
constexpr const char *W = "org.kde.StatusNotifierWatcher", *WP = "/StatusNotifierWatcher", *IF = "org.kde.StatusNotifierItem";
constexpr int kSlots = 16;

struct Item {
    std::string key, service, path;
    std::string id, title, status, icon_name, att_name, theme_path, menu;
    bool item_is_menu = false;
    pixman_image_t *pix = nullptr;     // IconPixmap (best size), owned
    pixman_image_t *att_pix = nullptr;
    bool queued = false;
    sd_bus_slot *sig = nullptr;
    ~Item() {
        if (pix) pixman_image_unref(pix);
        if (att_pix) pixman_image_unref(att_pix);
        if (sig) sd_bus_slot_unref(sig);
    }
};
std::vector<std::unique_ptr<Item>> g_items;
std::vector<Item *> g_shown;            // visible ones, in registration order
Signal<> changed;
std::string g_host;
std::unique_ptr<Menu> g_menu;

void publish() {
    g_shown.clear();
    for (auto &i : g_items) if (i->status != "Passive" && (!i->icon_name.empty() || i->pix || !i->att_name.empty())) g_shown.push_back(i.get());
    changed.emit();
}

pixman_image_t *read_pixmap(sd_bus_message *m, int want) {
    // a(iiay): ARGB32 in network byte order; keep the smallest one ≥ want, else the largest
    pixman_image_t *best = nullptr;
    int bw = 0;
    if (sd_bus_message_enter_container(m, 'a', "(iiay)") <= 0) return nullptr;
    struct C { int w, h; const uint8_t *d; size_t n; };
    std::vector<C> cands;
    while (sd_bus_message_enter_container(m, 'r', "iiay") > 0) {
        int32_t w = 0, h = 0;
        const void *d = nullptr;
        size_t n = 0;
        sd_bus_message_read(m, "ii", &w, &h);
        sd_bus_message_read_array(m, 'y', &d, &n);
        sd_bus_message_exit_container(m);
        if (w > 0 && h > 0 && w <= 512 && h <= 512 && n >= size_t(w) * size_t(h) * 4) cands.push_back({w, h, static_cast<const uint8_t *>(d), n});
    }
    sd_bus_message_exit_container(m);
    const C *pick = nullptr;
    for (auto &c : cands)
        if (!pick || (c.w >= want && (pick->w < want || c.w < pick->w)) || (pick->w < want && c.w > pick->w)) pick = &c;
    if (!pick) return nullptr;
    bw = pick->w;
    best = pixman_image_create_bits(PIXMAN_a8r8g8b8, pick->w, pick->h, nullptr, 0);
    auto *dst = reinterpret_cast<uint32_t *>(pixman_image_get_data(best));
    int ds_ = pixman_image_get_stride(best) / 4;
    for (int y = 0; y < pick->h; y++)
        for (int x = 0; x < bw; x++) {
            uint32_t v;
            memcpy(&v, pick->d + (size_t(y) * size_t(bw) + size_t(x)) * 4, 4);
            v = ntohl(v);
            uint32_t a = v >> 24;
            uint32_t r = (v >> 16 & 255) * a / 255, g = (v >> 8 & 255) * a / 255, b = (v & 255) * a / 255;
            dst[y * ds_ + x] = a << 24 | r << 16 | g << 8 | b;
        }
    return best;
}

void read_props(Item *it) {
    it->queued = false;
    std::string key = it->key;
    get_all(bus::session(), it->service.c_str(), it->path.c_str(), IF, [key](const char *k, sd_bus_message *m) {
        Item *it = nullptr;
        for (auto &i : g_items) if (i->key == key) it = i.get();
        if (!it) return;
        if (!strcmp(k, "Id")) var_str(m, it->id);
        else if (!strcmp(k, "Title")) var_str(m, it->title);
        else if (!strcmp(k, "Status")) var_str(m, it->status);
        else if (!strcmp(k, "IconName")) var_str(m, it->icon_name);
        else if (!strcmp(k, "AttentionIconName")) var_str(m, it->att_name);
        else if (!strcmp(k, "IconThemePath")) var_str(m, it->theme_path);
        else if (!strcmp(k, "Menu")) var_str(m, it->menu);
        else if (!strcmp(k, "ItemIsMenu")) var_bool(m, it->item_is_menu);
        else if (!strcmp(k, "IconPixmap") || !strcmp(k, "AttentionIconPixmap")) {
            if (sd_bus_message_enter_container(m, 'v', "a(iiay)") > 0) {
                pixman_image_t *p = read_pixmap(m, 32);
                sd_bus_message_exit_container(m);
                pixman_image_t *&dst = k[0] == 'I' ? it->pix : it->att_pix;
                if (dst) pixman_image_unref(dst);
                dst = p;
            }
        }
    }, [](bool) { publish(); });
}
void queue_props(Item *it) {
    if (it->queued) return;
    it->queued = true;
    std::string key = it->key;
    Loop::get().defer([key] { for (auto &i : g_items) if (i->key == key) read_props(i.get()); });
}

int on_item_signal(sd_bus_message *m, void *ud, sd_bus_error *) {
    std::string *key = static_cast<std::string *>(ud);
    for (auto &i : g_items)
        if (i->key == *key) {
            const char *mem = sd_bus_message_get_member(m);
            if (mem && !strcmp(mem, "NewStatus")) {
                const char *s = nullptr;
                if (sd_bus_message_read(m, "s", &s) >= 0 && s) { i->status = s; publish(); }
            } else queue_props(i.get());
        }
    return 0;
}

void add(const std::string &key) {
    for (auto &i : g_items) if (i->key == key) return;
    auto it = std::make_unique<Item>();
    it->key = key;
    size_t sl = key.find('/');
    it->service = sl == std::string::npos ? key : key.substr(0, sl);
    it->path = sl == std::string::npos ? "/StatusNotifierItem" : key.substr(sl);
    std::string rule = "type='signal',sender='" + it->service + "',path='" + it->path + "',interface='" + IF + "'";
    auto *k = new std::string(key);
    sd_bus_add_match_async(bus::session(), &it->sig, rule.c_str(), on_item_signal, nullptr, k);
    sd_bus_slot_set_destroy_callback(it->sig, [](void *p) { delete static_cast<std::string *>(p); });
    Item *raw = it.get();
    g_items.push_back(std::move(it));
    read_props(raw);
}
void remove(const std::string &key) {
    for (size_t i = 0; i < g_items.size(); i++)
        if (g_items[i]->key == key) { g_items.erase(g_items.begin() + long(i)); publish(); return; }
}

void register_host() {
    call(bus::session(), W, WP, W, "RegisterStatusNotifierHost", [](sd_bus_message *m) { sd_bus_message_append(m, "s", g_host.c_str()); }, {});
    get_prop(bus::session(), W, WP, W, "RegisteredStatusNotifierItems", [](sd_bus_message *m) {
        std::vector<std::string> v;
        if (m) var_strv(m, v);
        // drop items the watcher no longer lists (watcher restarted)
        for (size_t i = g_items.size(); i-- > 0;) {
            bool keep = false;
            for (auto &k : v) if (k == g_items[i]->key) keep = true;
            if (!keep) g_items.erase(g_items.begin() + long(i));
        }
        for (auto &k : v) add(k);
        publish();
    });
}

// ---- dbusmenu → S3 menu
MenuItem parse_node(sd_bus_message *m, const std::string &svc, const std::string &path, bool &ok) {
    // (ia{sv}av)
    MenuItem mi;
    ok = false;
    if (sd_bus_message_enter_container(m, 'r', "ia{sv}av") <= 0) return mi;
    int32_t id = 0;
    sd_bus_message_read(m, "i", &id);
    std::string label, type, toggle;
    int32_t tstate = 0;
    bool enabled = true, visible = true, submenu = false;
    each_dict(m, [&](const char *k, sd_bus_message *m) {
        if (!strcmp(k, "label")) var_str(m, label);
        else if (!strcmp(k, "type")) var_str(m, type);
        else if (!strcmp(k, "enabled")) var_bool(m, enabled);
        else if (!strcmp(k, "visible")) var_bool(m, visible);
        else if (!strcmp(k, "toggle-type")) var_str(m, toggle);
        else if (!strcmp(k, "toggle-state")) var_i32(m, tstate);
        else if (!strcmp(k, "icon-name")) var_str(m, mi.icon);
        else if (!strcmp(k, "children-display")) { std::string s; var_str(m, s); submenu = s == "submenu"; }
    });
    // av of children
    if (sd_bus_message_enter_container(m, 'a', "v") > 0) {
        while (sd_bus_message_enter_container(m, 'v', "(ia{sv}av)") > 0) {
            bool cok;
            MenuItem c = parse_node(m, svc, path, cok);
            if (cok) mi.children.push_back(std::move(c));
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    // mnemonics: "_File" → "File", "__" → "_"
    std::string t;
    for (size_t i = 0; i < label.size(); i++) {
        if (label[i] == '_') { if (i + 1 < label.size() && label[i + 1] == '_') { t += '_'; i++; } continue; }
        t += label[i];
    }
    mi.text = t;
    mi.separator = type == "separator";
    mi.enabled = enabled;
    mi.visible = visible;
    mi.checkable = !toggle.empty();
    mi.checked = tstate == 1;
    (void)submenu;
    std::string s = svc, p = path;
    mi.act = [s, p, id] {
        call(bus::session(), s.c_str(), p.c_str(), "com.canonical.dbusmenu", "Event", [id](sd_bus_message *m) {
            sd_bus_message_append(m, "isvu", id, "clicked", "i", 0, uint32_t(0));
        }, [](sd_bus_message *) {});
    };
    if (!mi.children.empty())
        mi.on_children = [s, p, id] {
            call(bus::session(), s.c_str(), p.c_str(), "com.canonical.dbusmenu", "AboutToShow",
                 [id](sd_bus_message *m) { sd_bus_message_append(m, "i", id); }, [](sd_bus_message *) {});
        };
    ok = true;
    return mi;
}

void show_menu(const std::string &svc, const std::string &path, float x, float bar_w) {
    // AboutToShow lets the app fill the menu; the layout is asked right after (same order on the bus)
    call(bus::session(), svc.c_str(), path.c_str(), "com.canonical.dbusmenu", "AboutToShow",
         [](sd_bus_message *m) { sd_bus_message_append(m, "i", 0); }, [](sd_bus_message *) {});
    call(bus::session(), svc.c_str(), path.c_str(), "com.canonical.dbusmenu", "GetLayout",
         [](sd_bus_message *m) { sd_bus_message_append(m, "iias", 0, -1, 0); },
         [svc, path, x, bar_w](sd_bus_message *m) {
             if (!m) return;
             uint32_t rev = 0;
             sd_bus_message_read(m, "u", &rev);
             bool ok;
             MenuItem root = parse_node(m, svc, path, ok);
             if (!ok || root.children.empty()) return;
             if (!g_menu) g_menu = std::make_unique<Menu>();
             MenuStyle st = MenuStyle::tray();
             int left = int(std::min(x, bar_w - st.width - 8));
             bool top = config::get("delayosrc", "Shell", "layout", "taskbar") == "dock";
             g_menu->popup(std::move(root.children), st, (top ? LayerSpec::AnchorTop : LayerSpec::AnchorBottom) | LayerSpec::AnchorLeft, std::max(8, left), 8);
         });
}

// ---- one bar slot per visible tray item (the bar's StatusItem gives each slot its own hover and click)
class Slot : public StatusItem {
public:
    int k;
    int conn;
    float bar_w = 1920, x = 0, bar_h = 43, bar_s = 1;
    explicit Slot(int k_) : k(k_) {
        boot();
        conn = changed.connect([this] {
            bool want = k < int(g_shown.size());
            if (want != had && relayout) { had = want; relayout(); }
            else if (want && invalidate) invalidate();
        });
        had = k < int(g_shown.size());
    }
    ~Slot() override { changed.disconnect(conn); }
    bool had = false;
    Item *item() const { return k < int(g_shown.size()) ? g_shown[size_t(k)] : nullptr; }
    float width(float) override { return item() ? 30 : 0; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        bar_w = float(pixman_image_get_width(c.image())) / c.scale();
        bar_h = float(pixman_image_get_height(c.image())) / c.scale();
        bar_s = c.scale();
        x = r.x;
        Item *it = item();
        if (!it) return;
        bool d = theme::get().dark;
        Color bg = press ? (d ? Color::white(.10f) : Color::black(.08f)) : hover ? (d ? Color::white(.06f) : Color::black(.05f)) : Color{};
        if (bg.a) c.round(r, theme::T::rSm, bg);
        bool att = it->status == "NeedsAttention";
        const std::string &nm = att && !it->att_name.empty() ? it->att_name : it->icon_name;
        pixman_image_t *pix = att && it->att_pix ? it->att_pix : it->pix;
        bool ok = false;
        if (!nm.empty()) {
            if (!it->theme_path.empty() && nm[0] != '/') {
                // an app's own icon folder first (IconThemePath)
                for (const char *ext : {".svg", ".png"}) {
                    std::string p = it->theme_path + "/" + nm + ext;
                    struct stat st;
                    if (!ok && stat(p.c_str(), &st) == 0) ok = icon(c, p, r, 16);
                }
            }
            if (!ok) ok = icon(c, nm, r, 16);
        }
        if (!ok && pix) { c.image_scaled(pix, Rect{r.x + (r.w - 16) / 2, r.y + (r.h - 16) / 2, 16, 16}); ok = true; }
        if (!ok) glyph(c, "grid", r, 14, text2());
    }
    void click(uint32_t b) override {
        Item *it = item();
        if (!it) return;
        std::string svc = it->service, path = it->path, menu = it->menu;
        // global point of the icon centre (Plasma passes screen coordinates): the bar is at the top
        // only in the "dock" layout, else at the bottom of the first output
        int sx = int(x + 15), sy = int(bar_h / 2);
        if (config::get("delayosrc", "Shell", "layout", "taskbar") != "dock") {
            auto &o = Wl::get().outputs;
            if (!o.empty() && o[0]->height && bar_s > 0) sy = int(float((o[0]->transform & 1) ? o[0]->width : o[0]->height) / bar_s - bar_h / 2);
        }
        float bx = x, bw = bar_w;
        if (b == BTN_LEFT) {
            if (it->item_is_menu && !menu.empty()) { show_menu(svc, menu, bx, bw); return; }
            call(bus::session(), svc.c_str(), path.c_str(), IF, "Activate", [sx, sy](sd_bus_message *m) { sd_bus_message_append(m, "ii", sx, sy); },
                 [svc, menu, bx, bw](sd_bus_message *m) { if (!m && !menu.empty()) show_menu(svc, menu, bx, bw); });
        } else if (b == BTN_MIDDLE) {
            call(bus::session(), svc.c_str(), path.c_str(), IF, "SecondaryActivate", [sx, sy](sd_bus_message *m) { sd_bus_message_append(m, "ii", sx, sy); }, {});
        } else if (b == BTN_RIGHT) {
            if (!menu.empty()) show_menu(svc, menu, bx, bw);
            else call(bus::session(), svc.c_str(), path.c_str(), IF, "ContextMenu", [sx, sy](sd_bus_message *m) { sd_bus_message_append(m, "ii", sx, sy); }, {});
        }
    }
    void scroll(float dy) override {
        Item *it = item();
        if (!it || dy == 0) return;
        int32_t d = dy > 0 ? -120 : 120;
        call(bus::session(), it->service.c_str(), it->path.c_str(), IF, "Scroll", [d](sd_bus_message *m) { sd_bus_message_append(m, "is", d, "vertical"); }, {});
    }
};

template <int K> struct SlotReg { bar::StatusReg r{300 + K, [] { return (StatusItem *)new Slot(K); }}; };
SlotReg<0> s0; SlotReg<1> s1; SlotReg<2> s2; SlotReg<3> s3_; SlotReg<4> s4; SlotReg<5> s5; SlotReg<6> s6; SlotReg<7> s7;
SlotReg<8> s8; SlotReg<9> s9; SlotReg<10> s10; SlotReg<11> s11; SlotReg<12> s12; SlotReg<13> s13; SlotReg<14> s14; SlotReg<15> s15;
}

void start() {
    sd_bus *b = bus::session();
    if (!b || !g_host.empty()) return;
    g_host = "org.kde.StatusNotifierHost-" + std::to_string(getpid());
    sd_bus_request_name_async(b, nullptr, g_host.c_str(), 0, [](sd_bus_message *, void *, sd_bus_error *) { register_host(); return 0; }, nullptr);
    sd_bus_match_signal_async(b, nullptr, W, WP, W, "StatusNotifierItemRegistered", [](sd_bus_message *m, void *, sd_bus_error *) {
        const char *k = nullptr;
        if (sd_bus_message_read(m, "s", &k) >= 0 && k) add(k);
        return 0;
    }, nullptr, nullptr);
    sd_bus_match_signal_async(b, nullptr, W, WP, W, "StatusNotifierItemUnregistered", [](sd_bus_message *m, void *, sd_bus_error *) {
        const char *k = nullptr;
        if (sd_bus_message_read(m, "s", &k) >= 0 && k) remove(k);
        return 0;
    }, nullptr, nullptr);
    // the watcher (kded6) restarted: register again
    std::string rule = std::string("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='") + W + "'";
    sd_bus_add_match_async(b, nullptr, rule.c_str(), [](sd_bus_message *m, void *, sd_bus_error *) {
        const char *n = nullptr, *o = nullptr, *nw = nullptr;
        if (sd_bus_message_read(m, "sss", &n, &o, &nw) >= 0 && nw && *nw) register_host();
        return 0;
    }, nullptr, nullptr);
}
}
}
