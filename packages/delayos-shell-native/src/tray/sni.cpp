// 하는 일: 시스템 트레이 (StatusNotifierItem 호스트). kded 의 StatusNotifierWatcher 에 호스트로 등록하고, 앱 아이콘을
//          바 오른쪽 그룹 맨 앞(300..)에 그려요. X11 트레이 앱은 xembedsniproxy 가 SNI 로 바꿔 줘서 똑같이 보여요.
//          왼쪽 클릭 Activate (메뉴뿐인 앱은 메뉴), 가운데 SecondaryActivate, 오른쪽 메뉴(com.canonical.dbusmenu → S3 메뉴),
//          휠 Scroll. 아이콘이 바뀌면 신호로만 다시 읽어요 (주기 질의 없음). 상태가 Passive 인 항목은 숨겨요.
//          모든 항목을 알약 안에 바로 보여요 (fcitx 한/A 는 맨 끝, 네트워크 바로 왼쪽). 자리(bar::tray_room, 최대 8 칸)를 넘는 것만 ^ 단추(290)의 펼침 창에.
// 부르는 곳: bar (StatusReg 290 ^ 단추, 300..307: 트레이 항목 하나씩), s3::boot (start).
#include "bar/bar.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "power/menu.h"
#include "session/kit.h"
#include "ui/theme.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>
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
std::vector<Item *> g_shown;            // shown in the pill, registration order, the IME (fcitx 한/A) last
std::vector<Item *> g_over;             // past the pill's slots: behind the ^ overflow flyout
constexpr size_t kSlots = 8;            // SlotReg 300..307
size_t g_cap = kSlots;                  // slots that fit (bar::tray_room), the IME included
bool g_room_queued = false;
// slots that fit in the narrowest bar for `total` icons: 30 px each, 24 more for the ^ when some do not fit
size_t room_slots(size_t total) {
    float room = -1;
    for (Output *o : Wl::get().outputs) {
        float r = bar::tray_room(o);
        if (r >= 0) room = room < 0 ? r : std::min(room, r);
    }
    if (room < 0) return kSlots;           // not laid out yet
    size_t n = size_t(room / 30);
    if (total > n) n = size_t(std::max(0.f, room - 24) / 30);
    return std::min(n, kSlots);
}
Signal<> changed;
std::string g_host;
std::unique_ptr<Menu> g_menu;

void publish() {
    g_shown.clear();
    g_over.clear();
    Item *ime = nullptr;
    for (auto &i : g_items) {
        if (i->status == "Passive" || (i->icon_name.empty() && !i->pix && i->att_name.empty())) continue;
        if (i->id == "Fcitx") { ime = i.get(); continue; }   // 한/A: last, right next to the network icon
        g_shown.push_back(i.get());
    }
    g_cap = room_slots(g_shown.size() + (ime ? 1 : 0));
    size_t room = g_cap > 0 && ime ? g_cap - 1 : g_cap;   // 한/A always stays in the pill
    if (g_shown.size() > room) { g_over.assign(g_shown.begin() + long(room), g_shown.end()); g_shown.resize(room); }
    if (ime) g_shown.push_back(ime);
    changed.emit();
}

// the room may change without the items changing (dock, scale, layout); the first layout can come before room_changed
void check_room() {
    if (g_room_queued) return;
    size_t total = g_shown.size() + g_over.size();
    if (room_slots(total) == g_cap) return;
    g_room_queued = true;
    Loop::get().defer([] { g_room_queued = false; publish(); });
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

bool alive(const Item *it) { for (auto &i : g_items) if (i.get() == it) return true; return false; }

// ---- geometry: the bar slot's x is relative to its surface (the system group in split mode, the full-width
// taskbar otherwise); popups need output coordinates
float to_out_x(float x, float bar_w) {
    BarEdge e = bar_edge();
    return e.split ? out_lw() - float(e.right) - bar_w + x : x;
}

// fcitx's text icon (한/A, no IconName): fcitx draws it white with a black outline (its TrayTextColor /
// TrayOutlineColor), which on the light panel showed only the outline (final ISO test 16). Drawn here in the theme's
// text colour instead, from the white fill alone (the outline is dropped).
pixman_image_t *tinted(pixman_image_t *src, Color col) {
    static pixman_image_t *out = nullptr;
    static uint64_t last_key = 0;
    static Color last_col;
    int w = pixman_image_get_width(src), h = pixman_image_get_height(src);
    // keyed by the pixels (fcitx sends a new pixmap for 한 / A, possibly at the same address)
    uint64_t key = 1469598103934665603ull ^ uint64_t(w) << 32 ^ uint64_t(h);
    {
        auto *p = reinterpret_cast<const uint32_t *>(pixman_image_get_data(src));
        size_t n = size_t(pixman_image_get_stride(src) / 4) * size_t(h);
        for (size_t i = 0; i < n; i++) key = (key ^ p[i]) * 1099511628211ull;
    }
    if (out && key == last_key && col == last_col) return out;
    if (out) pixman_image_unref(out);
    out = pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0);
    auto *s = reinterpret_cast<const uint32_t *>(pixman_image_get_data(src));
    auto *d = reinterpret_cast<uint32_t *>(pixman_image_get_data(out));
    int ss = pixman_image_get_stride(src) / 4, dsd = pixman_image_get_stride(out) / 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t px = s[y * ss + x], a = px >> 24;
            // only the white fill counts: the black outline also took the colour and filled the counters of 한 into
            // one illegible blob (final ISO retest N10). Premultiplied: the brightest channel ~ the fill's coverage.
            a = std::min(a, std::max({px >> 16 & 255u, px >> 8 & 255u, px & 255u}));
            d[y * dsd + x] = a << 24 | (col.r * a / 255) << 16 | (col.g * a / 255) << 8 | (col.b * a / 255);
        }
    last_key = key;
    last_col = col;
    return out;
}

// px: 16 in the taskbar pill and the overflow popup; 20 in the dock top bar (the QML Plasma tray in its 28 px panel)
void draw_item(Canvas &c, const Item *it, const Rect &r, float alpha = 1.f, int px = 16) {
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
                if (!ok && stat(p.c_str(), &st) == 0) ok = icon(c, p, r, px, alpha);
            }
        }
        if (!ok) ok = icon(c, nm, r, px, alpha);
    }
    if (!ok && pix) { if (it->id == "Fcitx" && it->icon_name.empty()) pix = tinted(pix, text1());
        c.image_scaled(pix, Rect{r.x + (r.w - px) / 2, r.y + (r.h - px) / 2, float(px), float(px)}); ok = true; }
    if (!ok) glyph(c, "grid", r, 14, text2().with_alpha(alpha));
}

void activate(Item *it, int sx, int sy, bool secondary = false);
// the item's menu: its dbusmenu (or "Open menu" → ContextMenu when it has none) + pin/unpin.
// left/bottom: output-logical placement (menu's left edge, distance of its bottom from the output bottom).
void item_menu(Item *it, float left, int bottom, Popup *owner, int sx, int sy);

void activate(Item *it, int sx, int sy, bool secondary) {
    std::string svc = it->service, path = it->path, menu = it->menu;
    call(bus::session(), svc.c_str(), path.c_str(), IF, secondary ? "SecondaryActivate" : "Activate",
         [sx, sy](sd_bus_message *m) { sd_bus_message_append(m, "ii", sx, sy); }, {});
}

void wrap_close(std::vector<MenuItem> &v, Popup *owner) {
    for (auto &m : v) {
        if (m.act && owner) { auto f = std::move(m.act); m.act = [f, owner] { f(); owner->close(); }; }
        wrap_close(m.children, owner);
    }
}

void open_menu(std::vector<MenuItem> rows, Item *, float left, int bottom, Popup *owner) {
    if (rows.empty()) return;
    wrap_close(rows, owner);
    if (!g_menu) g_menu = std::make_unique<Menu>();
    MenuStyle st = MenuStyle::tray();
    float l = std::max(8.f, std::min(left, out_lw() - st.width - 8));
    g_menu->popup(std::move(rows), st, LayerSpec::AnchorBottom | LayerSpec::AnchorLeft, int(l), bottom, owner, nullptr, true);
}

void item_menu(Item *it, float left, int bottom, Popup *owner, int sx, int sy) {
    std::string svc = it->service, path = it->path, menu = it->menu;
    if (menu.empty() || menu == "/NO_DBUSMENU") {
        // no exported menu: the app draws its own (xembedsniproxy forwards a right click to the X11 icon)
        MenuItem o;
        o.text = _("Open menu");
        o.act = [svc, path, sx, sy] {
            call(bus::session(), svc.c_str(), path.c_str(), IF, "ContextMenu", [sx, sy](sd_bus_message *m) { sd_bus_message_append(m, "ii", sx, sy); }, {});
        };
        std::vector<MenuItem> v;
        v.push_back(std::move(o));
        open_menu(std::move(v), it, left, bottom, owner);
        return;
    }
    // AboutToShow lets the app fill the menu; the layout is asked right after (same order on the bus)
    call(bus::session(), svc.c_str(), menu.c_str(), "com.canonical.dbusmenu", "AboutToShow",
         [](sd_bus_message *m) { sd_bus_message_append(m, "i", 0); }, [](sd_bus_message *) {});
    call(bus::session(), svc.c_str(), menu.c_str(), "com.canonical.dbusmenu", "GetLayout",
         [](sd_bus_message *m) { sd_bus_message_append(m, "iias", 0, -1, 0); },
         [it, svc, menu, left, bottom, owner](sd_bus_message *m) {
             if (!alive(it)) return;
             std::vector<MenuItem> rows;
             if (m) {
                 uint32_t rev = 0;
                 sd_bus_message_read(m, "u", &rev);
                 bool ok;
                 MenuItem root = parse_node(m, svc, menu, ok);
                 if (ok) rows = std::move(root.children);
             }
             if (owner && !owner->shown()) return;   // the flyout closed (or is closing) meanwhile
             open_menu(std::move(rows), it, left, bottom, owner);
         });
}

// ---- the overflow flyout: a small grid above the chevron
class Flyout : public Popup {
public:
    static constexpr float kCell = 40, kPad = 6;
    Flyout() : Popup([] {
        LayerSpec s;
        s.layer = LayerSpec::Top;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        s.width = 100; s.height = 52;
        s.exclusive = -1;
        s.keyboard = LayerSpec::KbOnDemand;
        s.ns = "delayos-tray";
        return s;
    }()) {
        conn_ = changed.connect([this] {
            if (!visible()) return;
            if (g_over.empty()) { close(); return; }
            if (kb_ >= int(g_over.size())) kb_ = int(g_over.size()) - 1;
            hover_ = press_ = -1;
            place();
            invalidate();
        });
    }
    ~Flyout() override { changed.disconnect(conn_); }
    float cx = 0;                       // output x of the chevron's centre (set before open)

    int cols() const { int n = int(g_over.size()); return std::max(1, std::min(n, n <= 4 ? n : (n <= 9 ? 3 : 5))); }
    int rows() const { return (int(g_over.size()) + cols() - 1) / cols(); }
    float fw() const { return 2 * kPad + kCell * float(cols()); }
    float fh() const { return 2 * kPad + kCell * float(rows()); }
    void place() {
        BarEdge e = bar_edge();
        float right = std::max(8.f, out_lw() - (cx + fw() / 2));
        set_margin(0, int(std::lround(right)), e.bottom, 0);
        set_size(int(fw()), int(fh()));
    }
    void opened() override { hover_ = press_ = kb_ = -1; place(); }
    void about_to_hide() override { if (g_menu && g_menu->visible()) g_menu->dismiss(); }

    Rect cell(int i) const {
        int c = cols();
        return {kPad + kCell * float(i % c), kPad + kCell * float(i / c), kCell, kCell};
    }
    int hit(float x, float y) const {
        for (int i = 0; i < int(g_over.size()); i++) if (cell(i).contains(x, y)) return i;
        return -1;
    }
    void inval_cell(int i) { if (i >= 0 && i < int(g_over.size())) invalidate(cell(i)); }

    void paint(Canvas &c, const Rect &dirty) override {
        surface_bg(c, float(w_), float(h_), theme::T::rMd, glass_dark(), rim(), true);
        for (int i = 0; i < int(g_over.size()); i++) {
            Rect r = cell(i);
            if (r.x > dirty.x + dirty.w || r.y > dirty.y + dirty.h || r.x + r.w < dirty.x || r.y + r.h < dirty.y) continue;
            Rect hl = r.inset(2);
            if (i == press_) c.round(hl, theme::T::rSm, pressed());
            else if (i == hover_ || i == kb_) c.round(hl, theme::T::rSm, hover_strong());
            if (i == kb_) c.border(hl, theme::T::rSm, 1.5f, theme::get().accent);   // keyboard focus ring
            draw_item(c, g_over[size_t(i)], r);
        }
    }
    void pointer_motion(float x, float y) override {
        int h = hit(x, y);
        if (h != hover_) { int o = hover_; hover_ = h; inval_cell(o); inval_cell(h); }
    }
    void pointer_enter(float x, float y) override { pointer_motion(x, y); }
    void pointer_leave() override { int o = hover_; hover_ = -1; inval_cell(o); }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        int h = hit(x, y);
        if (pressed) {
            int o = press_; press_ = h; inval_cell(o); inval_cell(h);
            if (h >= 0 && b == BTN_RIGHT) menu_for(h);
            return;
        }
        int p = press_;
        press_ = -1;
        inval_cell(p);
        if (p < 0 || p != h) return;
        if (b == BTN_LEFT) act(h, false);
        else if (b == BTN_MIDDLE) act(h, true);
    }
    void pointer_axis(float, float dy) override {
        if (hover_ < 0 || dy == 0) return;
        Item *it = g_over[size_t(hover_)];
        int32_t d = dy > 0 ? -120 : 120;
        call(bus::session(), it->service.c_str(), it->path.c_str(), IF, "Scroll", [d](sd_bus_message *m) { sd_bus_message_append(m, "is", d, "vertical"); }, {});
    }
    void key(const KeyEvent &e) override {
        if (g_menu && g_menu->visible() && g_menu->forward_key(e)) return;
        if (!e.pressed) return;
        int n = int(g_over.size()), c = cols();
        if (!n) { Popup::key(e); return; }
        int k = kb_;
        switch (e.sym) {
        case XKB_KEY_Right: k = k < 0 ? 0 : std::min(n - 1, k + 1); break;
        case XKB_KEY_Left: k = k < 0 ? 0 : std::max(0, k - 1); break;
        case XKB_KEY_Down: k = k < 0 ? 0 : (k + c < n ? k + c : k); break;
        case XKB_KEY_Up: k = k < 0 ? 0 : (k - c >= 0 ? k - c : k); break;
        case XKB_KEY_Tab: k = (k + 1) % n; break;
        case XKB_KEY_ISO_Left_Tab: k = k <= 0 ? n - 1 : k - 1; break;
        case XKB_KEY_Home: k = 0; break;
        case XKB_KEY_End: k = n - 1; break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
            if (kb_ >= 0) act(kb_, false);
            return;
        case XKB_KEY_Menu:
            if (kb_ >= 0) menu_for(kb_);
            return;
        case XKB_KEY_F10:
            if (e.shift && kb_ >= 0) menu_for(kb_);
            return;
        default: Popup::key(e); return;
        }
        if (k != kb_) { int o = kb_; kb_ = k; inval_cell(o); inval_cell(k); }
    }

private:
    int hover_ = -1, press_ = -1, kb_ = -1, conn_ = -1;
    // output coordinates of a cell's centre (Activate/ContextMenu points)
    void cell_point(int i, int &sx, int &sy) const {
        Rect r = cell(i);
        BarEdge e = bar_edge();
        float left = cx + fw() / 2 - fw();
        left = std::min(left, out_lw() - 8 - fw());
        sx = int(left + r.x + r.w / 2);
        sy = int(out_lh() - float(e.bottom) - fh() + r.y + r.h / 2);
    }
    void act(int i, bool secondary) {
        Item *it = g_over[size_t(i)];
        int sx, sy;
        cell_point(i, sx, sy);
        close();
        activate(it, sx, sy, secondary);
    }
    void menu_for(int i) {
        Item *it = g_over[size_t(i)];
        int sx, sy;
        cell_point(i, sx, sy);
        BarEdge e = bar_edge();
        item_menu(it, float(sx) - 16, e.bottom + int(fh()) + 6, this, sx, sy);
    }
};
DS_POPUP("trayoverflow", Flyout);

// ---- the ^ chevron at the left end of the pill (only while something is in the overflow)
class Chevron : public StatusItem {
public:
    Chevron() {
        boot();
        conn_ = changed.connect([this] {
            bool want = !g_over.empty();
            if (want != had_ && relayout) { had_ = want; relayout(); }
            else if (invalidate) invalidate();
        });
        had_ = !g_over.empty();
    }
    ~Chevron() override { changed.disconnect(conn_); }
    float width(float) override { check_room(); return g_over.empty() ? 0 : 24; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        bar_w_ = float(pixman_image_get_width(c.image())) / c.scale();
        x_ = r.x + r.w / 2;
        if (g_over.empty()) return;
        bool d = theme::get().dark;
        auto *f = popups::get("trayoverflow", false);
        bool open = f && f->shown();
        Color bg = press ? (d ? Color::white(.10f) : Color::black(.08f)) : (hover || open) ? (d ? Color::white(.06f) : Color::black(.05f)) : Color{};
        if (bg.a) c.round(r, theme::T::rSm, bg);
        glyph(c, "chevron-up", r, 14, text1(), 1.6f);   // open: the background shows it
    }
    const char *popup() override { return "trayoverflow"; }
    void click(uint32_t b) override {
        if (b != BTN_LEFT || g_over.empty()) return;
        auto *f = static_cast<Flyout *>(popups::get("trayoverflow"));
        if (f->shown()) { f->close(); return; }
        f->cx = to_out_x(x_, bar_w_);
        f->on_visible = [this](bool) { if (invalidate) invalidate(); };   // ^ ↔ ∨ and the open background
        popups::show("trayoverflow");
    }
private:
    int conn_ = -1;
    bool had_ = false;
    float x_ = 0, bar_w_ = 1920;
};
bar::StatusReg g_chev{290, [] { return (StatusItem *)new Chevron(); }};

// ---- one pill slot per pinned tray item (the bar's StatusItem gives each slot its own hover and click)
class Slot : public StatusItem {
public:
    int k;
    int conn;
    float bar_w = 1920, x = 0, bar_h = 47;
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
    float width(float) override { if (k == 0) check_room(); return item() ? 30 : 0; }
    std::string tooltip() override { Item *it = item(); return it ? it->title : std::string(); }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        bar_w = float(pixman_image_get_width(c.image())) / c.scale();
        bar_h = float(pixman_image_get_height(c.image())) / c.scale();
        x = r.x;
        Item *it = item();
        if (!it) return;
        bool d = theme::get().dark;
        Color bg = press ? (d ? Color::white(.10f) : Color::black(.08f)) : hover ? (d ? Color::white(.06f) : Color::black(.05f)) : Color{};
        if (bg.a) c.round(r, theme::T::rSm, bg);
        draw_item(c, it, r, 1.f, bar::layout_name() == "dock" ? 20 : 16);
    }
    void point(int &sx, int &sy) const {
        BarEdge e = bar_edge();
        sx = int(to_out_x(x + 15, bar_w));
        sy = int(out_lh() - float(e.bottom - 10) + bar_h / 2);   // e.bottom - 10: output bottom → bar top
    }
    void click(uint32_t b) override {
        Item *it = item();
        if (!it) return;
        int sx, sy;
        point(sx, sy);
        if (b == BTN_LEFT) {
            // fcitx's 한/A: its Activate does nothing visible (G24); its menu lists the input methods, as Windows'
            // language button does
            bool ime = it->id == "Fcitx" && !it->menu.empty();
            if ((it->item_is_menu || ime) && !it->menu.empty()) { item_menu(it, to_out_x(x, bar_w), bar_edge().bottom, nullptr, sx, sy); return; }
            activate(it, sx, sy);
        } else if (b == BTN_MIDDLE) {
            activate(it, sx, sy, true);
        } else if (b == BTN_RIGHT) {
            item_menu(it, to_out_x(x, bar_w), bar_edge().bottom, nullptr, sx, sy);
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
}

void start() {
    sd_bus *b = bus::session();
    if (!b || !g_host.empty()) return;
    bar::room_changed.connect([] { check_room(); });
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
