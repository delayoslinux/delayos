// 하는 일: 파일 탐색기의 C++ 판(libdelayui)이에요. 창·탭·길 찾기·사이드바·목록/아이콘 보기·명령 막대·상태 막대와
//          복사/이동/삭제/이름 바꾸기/되돌리기를 core/ 위에서 해요. 오래 걸리는 일은 일꾼 스레드(sk::work)에서 하고
//          결과만 화면 스레드로 돌려받아요.
// 부르는 곳: meson 이 delay-files-native 로 만들어요. 파이썬 판(apps/files)은 이게 다 통과할 때까지 예비로 남겨요.
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/apps.h"
#include "core/drives.h"
#include "core/fileops.h"
#include "core/i18n.h"
#include "core/info.h"
#include "core/mime.h"
#include "core/ops.h"
#include "core/thumbs.h"
#include "core/util.h"
#include "core/loop.h"
#include "gfx/picture.h"
#include "listing.h"
#include "panes.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <memory>
#include <mutex>
#include <set>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
namespace core = dsf::core;
using TT = ds::theme::T;
using sk::tr;

namespace {

const theme::T &th() { return theme::get(); }

std::string repl(std::string s, const std::string &key, const std::string &val) {
    size_t p = s.find(key);
    if (p != std::string::npos) s.replace(p, key.size(), val);
    return core::josa(s);
}

std::string home_dir() {
    const char *h = getenv("HOME");
    return h && *h ? h : "/";
}

std::string uri_encode(const std::string &p) {
    static const char *hex = "0123456789ABCDEF";
    std::string o = "file://";
    for (unsigned char c : p) {
        if (isalnum(c) || strchr("-_.~/", c)) o += char(c);
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

std::string uri_decode(const std::string &u) {
    std::string s = u.compare(0, 7, "file://") == 0 ? u.substr(7) : u;
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}

std::string parent_of(const std::string &p) {
    if (p == "home:" || p == core::TRASH_URL || p.compare(0, 7, "search:") == 0 || p == "/") return "";
    std::string q = p;
    while (q.size() > 1 && q.back() == '/') q.pop_back();
    size_t k = q.rfind('/');
    if (k == std::string::npos) return "/";
    return k == 0 ? "/" : q.substr(0, k);
}

// one line of text, vertically centred in [y, y+h], cut to max_w
void draw_text(Canvas &c, const std::string &s, float size, Weight w, Color col, float x, float y, float h, float max_w,
               bool right = false) {
    if (s.empty()) return;
    TextLayout l;
    l.set(s, size, w, c.scale(), max_w);
    float base = y + (h - l.height()) / 2 + l.ascent();
    c.text(l, right ? x + max_w - l.width() : x, base, col);
}

const std::string &folder_svg() {
    static std::string p = [] {
        for (const char *c : {"/usr/share/delayos/apps/files/qml/folder.svg", "/usr/share/delayos/files/folder.svg"})
            if (access(c, R_OK) == 0) return std::string(c);
        return std::string();
    }();
    return p;
}

void draw_folder(Canvas &c, const Rect &r, std::function<void()> ready) {
    int px = int(r.w * c.scale() + .5f);
    if (!folder_svg().empty()) {
        if (auto img = picture::cached(folder_svg(), px, px, picture::Fit::Fit, ready)) {
            if (img->img) { c.image_scaled(img->img, r); return; }
        }
    }
    draw_icon(c, "folder", r);
}

struct Tab {
    std::string path = "home:";
    std::vector<std::string> back, fwd;
};

// file URIs (text/uri-list) from a drop
std::vector<std::string> drop_paths(const std::string &data) {
    std::vector<std::string> out;
    size_t a = 0;
    while (a < data.size()) {
        size_t b = data.find('\n', a);
        if (b == std::string::npos) b = data.size();
        std::string l = data.substr(a, b - a);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.compare(0, 7, "file://") == 0) out.push_back(uri_decode(l));
        a = b + 1;
    }
    return out;
}
bool offers_uris(const std::vector<std::string> &mimes) {
    for (auto &m : mimes) if (m == "text/uri-list") return true;
    return false;
}

// a list or grid that takes drops: onto a folder row = into that folder, elsewhere = into the open folder
template <class B>
class DropView : public B {
public:
    std::function<std::string(int)> folder_at;                                // folder path of a row, "" = not a folder
    std::function<void(const std::vector<std::string> &, const std::string &)> dropped;   // dest "" = the open folder
    std::function<void(int)> over;                                            // row under a drag (-1 none)
    std::function<std::string(int)> tip_at;                                   // name tooltip of a cell ("" = none)
    ~DropView() override { if (tip_timer_ >= 0) Loop::get().cancel(tip_timer_); }
    void on_move(float x, float y) override {
        B::on_move(x, y);
        if (!tip_at) return;
        int i = this->index_at(x, y);
        if (i == tip_i_) return;
        tip_i_ = i;
        if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
        if (tip_on_) { tip_on_ = false; this->update(); }
        if (i >= 0) tip_timer_ = Loop::get().after(600, [this, i] { tip_timer_ = -1; if (tip_i_ == i) { tip_on_ = true; this->update(); } });
    }
    void on_hover(bool on) override {
        B::on_hover(on);
        if (on) return;
        tip_i_ = -1;
        if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
        if (tip_on_) { tip_on_ = false; this->update(); }
    }
    void paint(Canvas &c, const Rect &dirty) override {
        B::paint(c, dirty);
        if (!tip_on_ || tip_i_ < 0 || !tip_at) return;
        std::string t = tip_at(tip_i_);
        if (t.empty()) return;
        const auto &T = th();
        TextLayout l;
        l.set(t, TT::fsSmall, Weight::Normal, c.scale());
        float w = std::ceil(l.width() + 18), h = std::ceil(l.height() + 12);
        Rect a = this->row_rect(tip_i_), v = this->rect;
        float x = std::clamp(a.x + (a.w - w) / 2, v.x + 4, std::max(v.x + 4, v.x + v.w - w - 4));
        float y = a.y + a.h + 2;
        if (y + h > v.y + v.h - 2) y = a.y - h - 2;
        Rect r{std::round(x), std::round(y), w, h};
        c.round(r, TT::rSm, T.popupBg());
        c.border(r, TT::rSm, 1, T.popupRim());
        c.text(l, r.x + 9, r.y + 6 + l.ascent(), T.text1());
    }
    bool on_key(const KeyEvent &e) override {      // Alt+Enter is "properties" (a window shortcut), not "open"
        if (e.pressed && e.alt && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter)) return false;
        return B::on_key(e);
    }
    bool on_drop_enter(const std::vector<std::string> &m) override { return offers_uris(m); }
    bool on_drop_motion(float x, float y) override { hint(x, y); return true; }
    void on_drop_leave() override { if (over) over(-1); }
    void on_drop(const std::string &, const std::string &data, float x, float y) override {
        std::string dst = target(x, y);
        if (over) over(-1);
        auto ps = drop_paths(data);
        if (!ps.empty() && dropped) dropped(ps, dst);
    }
private:
    int tip_i_ = -1, tip_timer_ = -1;
    bool tip_on_ = false;
    std::string target(float x, float y) { int i = this->index_at(x, y); return (i >= 0 && folder_at) ? folder_at(i) : std::string(); }
    void hint(float x, float y) {
        int i = this->index_at(x, y);
        if (over) over(i >= 0 && folder_at && !folder_at(i).empty() ? i : -1);
    }
};

class SideItem : public NavItem {
public:
    using NavItem::NavItem;
    std::function<void(float, float)> ctx;
    std::function<void(const std::vector<std::string> &)> drop_to;
    bool dropping = false;
    bool on_drop_enter(const std::vector<std::string> &m) override { return drop_to && offers_uris(m); }
    bool on_drop_motion(float, float) override { if (!dropping) { dropping = true; update(); } return true; }
    void on_drop_leave() override { if (dropping) { dropping = false; update(); } }
    void on_drop(const std::string &, const std::string &data, float, float) override { dropping = false; update(); auto ps = drop_paths(data); if (!ps.empty()) drop_to(ps); }
    void paint(Canvas &c, const Rect &d) override { NavItem::paint(c, d); if (dropping) c.border(rect, 8, 1.5f, th().accentBorder()); }
    bool on_press(float x, float y, int b) override { if (b == 0x111 && ctx) return true; return NavItem::on_press(x, y, b); }
    void on_click(float x, float y, int b) override {
        if (b == 0x111 && ctx) { ctx(0, 0); return; }
        NavItem::on_click(x, y, b);
    }
};

// the name field drawn over a row or tile while it is renamed (Enter or a click elsewhere = ok, Esc = cancel)
class RenameOverlay : public Overlay {
public:
    TextField *tf;
    Rect target;
    std::function<void(bool, std::string)> done;
    RenameOverlay() { tf = add<TextField>(std::string{}); tf->radius = 6; }
    void position(const Rect &) override { rect = target; }
    void arrange() override { tf->place(rect); }
    void paint(Canvas &c, const Rect &dirty) override { paint_children(c, dirty); }
    Widget *hit(float x, float y) override { if (Widget *h = Overlay::hit(x, y)) return h; return this; }
    bool on_press(float, float, int) override { finish(true); return true; }
    bool key(const KeyEvent &e) override { if (e.pressed && e.sym == XKB_KEY_Escape) finish(false); return true; }
    void finish(bool ok) {
        if (closing) return;
        auto d = std::move(done);
        std::string t = tf->text();
        dismiss();
        if (d) Loop::get().defer([d, ok, t] { d(ok, t); });
    }
};

class FilesApp;
FilesApp *g_app = nullptr;

// the DelayUI "more" glyph is three zero-length strokes: drawn as dots (found by S2)
class MoreButton : public IconButton {
public:
    explicit MoreButton(std::string tip_) : IconButton("", nullptr, std::move(tip_)) {}
    void paint(Canvas &c, const Rect &d) override {
        IconButton::paint(c, d);
        float cx = rect.x + rect.w / 2, cy = rect.y + rect.h / 2;
        for (int i = -1; i <= 1; i++) c.round({cx + i * 5 - 1.25f, cy - 1.25f, 2.5f, 2.5f}, 1.25f, th().text1());
    }
};

// ------------------------------------------------------------------------------------------------ list header
class ListHeader : public Widget {
public:
    std::function<void(const std::string &)> sort_by;
    std::string key = "name";
    bool desc = false, trash = false;
    // widths of the columns for a list of width w: the type, then the date column give way to the name in a narrow list
    struct ColW { float name, date, type, size; };
    static ColW colw(float w) {
        float d = 150, t = 130, s = 90, pad = 20;
        if (w - pad - d - t - s >= 200) { t += std::min(110.f, (w - pad - d - t - s - 200) * .6f); return {w - pad - d - t - s, d, t, s}; }   // a wide window gives the type column more room
        if (w - pad - d - s >= 170) return {w - pad - d - s, d, 0, s};
        if (w - pad - s >= 150) return {w - pad - s, 0, 0, s};
        return {std::max(100.f, w - pad), 0, 0, 0};
    }
    static float name_w(float w) { return colw(w).name; }
    Size measure(float) override { return {200, 32}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        float x = rect.x + 10;
        ColW cw = colw(rect.w);
        struct Col { const char *key; std::string text; float w; } cols[] = {{"name", tr("이름"), cw.name}, {"date", tr("수정한 날짜"), cw.date},
                                                                              {"type", trash ? sk::T("원래 위치", "Original location") : tr("유형"), cw.type}, {"size", tr("크기"), cw.size}};
        int i = 0;
        for (auto &col : cols) {
            if (col.w <= 0) continue;
            if (i++ > 0) c.fill({x, rect.y + 7, 1, 18}, t.divider());
            draw_text(c, col.text, 11, Weight::Normal, t.text2(), x + 10, rect.y, rect.h, col.w - 30);
            if (key == col.key) {
                TextLayout l;
                l.set(col.text, 11, Weight::Normal, c.scale(), 0);
                draw_glyph(c, desc ? "chevron-down" : "chevron-up", x + 10 + std::min(l.width(), col.w - 40) + 12, rect.y + rect.h / 2, 12, t.text2());
            }
            x += col.w;
        }
    }
    void on_click(float x, float, int b) override {
        if (b != 0x110 || !sort_by) return;
        float cx = rect.x + 10;
        ColW cw = colw(rect.w);
        const char *keys[] = {"name", "date", "type", "size"};
        float ws[] = {cw.name, cw.date, cw.type, cw.size};
        for (int i = 0; i < 4; i++) {
            if (ws[i] > 0 && x >= cx && x < cx + ws[i]) { sort_by(keys[i]); return; }
            cx += ws[i];
        }
    }
};

// ------------------------------------------------------------------------------------------------ breadcrumbs
class Crumbs : public Widget {
public:
    std::vector<core::info::Crumb> crumbs;
    std::function<void(const std::string &)> go;
    std::function<void()> edit;
    Size measure(float) override { return {200, 30}; }
    void set(std::vector<core::info::Crumb> c) { crumbs = std::move(c); update(); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        c.round(rect, TT::rSm, t.field());
        c.border(rect, TT::rSm, 1, t.fieldBorder());
        float x = rect.x + 10;
        for (size_t i = 0; i < crumbs.size(); i++) {
            TextLayout l;
            l.set(crumbs[i].name, 13, i + 1 == crumbs.size() ? Weight::Medium : Weight::Normal, c.scale(), 0);
            float w = l.width();
            if (x + w > rect.x + rect.w - 8) break;
            if ((int)i == hot_) c.round({x - 6, rect.y + 4, w + 12, rect.h - 8}, 8, t.hoverSoft());
            c.text(l, x, rect.y + (rect.h - l.height()) / 2 + l.ascent(), i + 1 == crumbs.size() ? t.text1() : t.text2());
            x += w + 6;
            if (i + 1 < crumbs.size()) { draw_glyph(c, "chevron-right", x + 4, rect.y + rect.h / 2, 12, t.text3()); x += 14; }
            xs_.resize(crumbs.size());
            xs_[i] = {x - w - (i + 1 < crumbs.size() ? 20 : 6), x - (i + 1 < crumbs.size() ? 14 : 0)};
        }
    }
    int at(float px) const {
        for (size_t i = 0; i < xs_.size() && i < crumbs.size(); i++)
            if (px >= xs_[i].first - 4 && px < xs_[i].second) return int(i);
        return -1;
    }
    void on_move(float x, float) override { int h = at(x); if (h != hot_) { hot_ = h; update(); } }
    void on_hover(bool on) override { if (!on) { hot_ = -1; update(); } }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float x, float, int b) override {
        if (b != 0x110) return;
        int i = at(x);
        if (i >= 0 && i + 1 < (int)crumbs.size() && go) go(crumbs[size_t(i)].path);
        else if (edit) edit();
    }
private:
    std::vector<std::pair<float, float>> xs_;
    int hot_ = -1;
};

// ------------------------------------------------------------------------------------------------ app
class FilesApp {
public:
    Window *win = nullptr;
    std::vector<Tab> tabs{Tab{}};
    int cur = 0;
    std::vector<fui::Entry> all, shown;
    std::string filter, sort_key = "name", select_after, rename_after;
    bool desc = false, hidden = false, grid = false, details = false, scanning = false, in_trash = false;
    std::atomic<uint64_t> gen{0};
    core::Ops ops;
    core::drives::DriveMonitor mon;
    std::vector<core::drives::Drive> drives;
    std::vector<std::string> pinned;
    std::string start_path;
    std::vector<std::string> clip;
    bool clip_cut = false;
    std::unique_ptr<core::thumbs::Thumbs> thumbs;
    int thumb_fd = -1, ino_fd = -1, ino_wd = -1, ino_timer = -1, search_timer = -1;
    std::string ino_path;
    // the open folder is watched: a file added, removed or renamed by another program shows up (debounced)
    void watch_dir(const std::string &p, bool on) {
        if (ino_fd < 0) return;
        if (on && ino_wd >= 0 && p == ino_path) return;                 // already watching it
        if (ino_wd >= 0) { inotify_rm_watch(ino_fd, ino_wd); ino_wd = -1; ino_path.clear(); }
        if (on) { ino_wd = inotify_add_watch(ino_fd, p.c_str(), IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF); if (ino_wd >= 0) ino_path = p; }
    }
    sk::Json conf = sk::Json::obj();

    Box *card_wrap = nullptr, *card = nullptr;
    Label *card_l = nullptr;
    ProgressBar *card_bar = nullptr;
    Button *card_btn = nullptr;
    std::function<void()> card_cancel;
    int card_timer = -1;
    dsf::Backend be;
    dsf::DetailsPane *dpane = nullptr;
    dsf::HomePage *homepage = nullptr;
    TabStrip *tabstrip = nullptr;
    DropView<ListView> *list = nullptr;
    DropView<GridView> *gridv = nullptr; GridView *homev = nullptr; int drop_row = -1; std::vector<std::string> dragging;
    ListHeader *header = nullptr;
    Crumbs *crumbs = nullptr;
    TextField *addr = nullptr, *search = nullptr;
    Label *status_l = nullptr, *drive_l = nullptr, *empty_l = nullptr, *empty_s = nullptr; Box *ebox = nullptr;
    ProgressBar *drive_bar = nullptr, *busy_bar = nullptr;
    Scroll *side = nullptr;
    Box *content = nullptr, *cmdbar = nullptr, *list_box = nullptr, *trash_btns = nullptr, *normal_btns = nullptr;
    Button *btn_new = nullptr;
    IconButton *b_back = nullptr, *b_fwd = nullptr, *b_up = nullptr, *b_paste = nullptr, *b_cut = nullptr, *b_copy = nullptr,
               *b_ren = nullptr, *b_del = nullptr, *b_grid = nullptr, *b_list = nullptr;

    std::string path() const { return tabs[size_t(cur)].path; }
    bool is_home() const { return path() == "home:"; }
    std::string conf_path() const {
        const char *x = getenv("XDG_CONFIG_HOME");
        return (x && *x ? std::string(x) : home_dir() + "/.config") + "/delayos-files.json";
    }
    void load_conf() {
        std::string s = sk::read_file(conf_path());
        if (!s.empty()) { sk::Json j = sk::Json::parse(s); if (j.is_obj()) conf = j; }
        hidden = conf["showHidden"].b();
        if (conf["sort"].is_str()) sort_key = conf["sort"].s();
        desc = conf["desc"].b();
        grid = conf["view"].str("list") == "grid";
        details = conf["details"].b();
        pinned.clear();
        for (auto &p : conf["pinned"].items()) if (p.is_str()) pinned.push_back(p.s());
    }
    void save_conf() {
        conf.set("showHidden", hidden).set("sort", sort_key).set("desc", desc).set("view", grid ? "grid" : "list").set("details", details);
        conf.set("pinned", sk::Json::strs(pinned));
        sk::write_file(conf_path(), conf.dump());
    }

    // ---- selection
    std::vector<std::string> selected_paths() const {
        std::vector<std::string> v;
        ListView *lv = grid ? (ListView *)gridv : list;
        if (!lv || is_home()) return v;
        for (int i : lv->selection()) if (i >= 0 && i < (int)shown.size()) v.push_back(shown[size_t(i)].path);
        return v;
    }
    int sel_count() const { return int(selected_paths().size()); }
    ListView *view() const { return is_home() ? (ListView *)homev : grid ? (ListView *)gridv : list; }

    // ---- listing
    void apply_filter() {
        shown = fui::filtered(all, core::lower_ascii(filter));
        fui::sort_entries(shown, sort_key, desc);
        refresh_view();
    }
    void refresh_view() {
        for (ListView *lv : {(ListView *)list, (ListView *)gridv, (ListView *)homev}) lv->reset();
        bool home = is_home();
        list_box->visible = !home && !grid;
        gridv->visible = !home && grid;
        homev->visible = false;
        if (homepage) { homepage->visible = home; if (home) { be.home_drive = core::drives::home_drive(); homepage->refresh(); } }
        header->key = sort_key; header->desc = desc; header->trash = in_trash;
        bool empty = !home && shown.empty() && !scanning;
        ebox->visible = empty;
        if (empty) {
            if (!filter.empty()) { empty_l->set_text(tr("검색 결과가 없어요")); empty_s->set_text(tr("다른 검색어로 찾아보세요.")); }
            else if (in_trash) { empty_l->set_text(tr("휴지통이 비어 있어요")); empty_s->set_text(tr("삭제한 항목은 휴지통을 비울 때까지 여기에 보관돼요.")); }
            else { empty_l->set_text(tr("이 폴더는 비어 있어요")); empty_s->set_text(tr("파일을 끌어다 놓거나 + 새로 만들기를 눌러 보세요.")); }
        }
        busy_bar->visible = scanning;
        if (!select_after.empty() && !scanning) {              // only once the scan that holds the item is in
            bool found = false;
            for (size_t i = 0; i < shown.size(); i++)
                if (shown[i].path == select_after) {
                    ListView *lv = view();
                    lv->set_current(int(i), true);
                    lv->reveal_row(int(i));
                    found = true;
                    break;
                }
            {
                select_after.clear();
                if (found && !rename_after.empty()) { std::string ra = rename_after; rename_after.clear(); Loop::get().defer([this, ra] { rename_inline(ra); }); }
                else rename_after.clear();
            }
        }
        update_chrome();
        win->request_layout();
    }
    void update_chrome() {
        const std::string p = path();
        in_trash = p == core::TRASH_URL;
        std::vector<core::info::Crumb> cr;
        if (p == "home:") cr = {{tr("홈"), "home:"}};
        else if (p.compare(0, 7, "search:") == 0) { std::string b = search_base(p); cr = {{core::display_name(b), b}, {tr("검색"), p}}; }
        else if (in_trash) cr = {{tr("휴지통"), core::TRASH_URL}};
        else cr = core::info::crumbs(p);
        crumbs->set(cr);
        auto &tab = tabs[size_t(cur)];
        b_back->enabled = !tab.back.empty();
        b_fwd->enabled = !tab.fwd.empty();
        b_up->enabled = !parent_of(p).empty();
        tabstrip->tabs.resize(tabs.size());
        for (size_t i = 0; i < tabs.size(); i++) tabstrip->tabs[i].title = title_of(tabs[i].path);
        tabstrip->current = cur;
        tabstrip->changed();
        trash_btns->visible = in_trash;
        normal_btns->visible = !in_trash && !is_home();
        btn_new->visible = !in_trash && !is_home();
        b_list->box = b_grid->box = 28;
        update_status();
        win->set_title(title_of(p) + " - " + tr("파일 탐색기"));
        side_selection();
    }
    std::string title_of(const std::string &p) const {
        if (p == "home:") return tr("홈");
        if (p == core::TRASH_URL) return tr("휴지통");
        if (p.compare(0, 7, "search:") == 0) return tr("검색");
        if (p == "/") return tr("이 컴퓨터");
        return core::display_name(p);
    }
    void update_status() {
        std::string left;
        if (is_home()) left = tr("빠른 액세스에 항목 7개");
        else {
            auto sel = selected_paths();
            int n = (int)shown.size();
            // Q4: "1 item" instead of "1 items" (Korean and English have the singular entry)
            std::string lg = ds::i18n::lang();
            bool one = n == 1 && (lg == "ko" || lg == "en");
            if (!sel.empty()) {
                int64_t b = 0;
                ListView *lv = view();
                for (int i : lv->selection()) if (i < n && !shown[size_t(i)].dir) b += shown[size_t(i)].size;
                left = one ? repl(tr("항목 1개 중 %d개 선택함"), "%d", std::to_string(sel.size()))
                           : repl(repl(tr("항목 %d개 중 %d개 선택함"), "%d", std::to_string(n)), "%d", std::to_string(sel.size()));
                if (b) left += "  ·  " + core::human_size(b);
            } else left = one ? std::string(tr("항목 1개")) : repl(tr("항목 %d개"), "%d", std::to_string(n));
        }
        status_l->set_text(left);
        struct statvfs st;
        if (statvfs(home_dir().c_str(), &st) == 0 && st.f_blocks) {
            double total = double(st.f_blocks) * st.f_frsize, free = double(st.f_bavail) * st.f_frsize;
            drive_l->set_text(repl(repl(tr("%(total)s 중 %(free)s 사용 가능"), "%(total)s", core::human_size((int64_t)total)), "%(free)s",
                                   core::human_size((int64_t)free)));
            drive_bar->set_value(float(1.0 - free / total));
        }
        bool any = !selected_paths().empty();
        for (IconButton *b : {b_cut, b_copy, b_ren, b_del}) b->enabled = any;
        b_ren->enabled = selected_paths().size() == 1;
        b_paste->enabled = !clip.empty();
        update_details();
    }
    void update_details() {
        if (!dpane) return;
        dpane->visible = details && !is_home();
        if (!dpane->visible) return;
        auto s = selected_paths();
        be.conf.showHidden = hidden;
        dpane->show_for(!s.empty() ? s[0] : (in_trash ? std::string() : path()), !s.empty(), in_trash);
    }
    void props() {
        auto s = selected_paths();
        if (s.size() == 1) dsf::show_props(win, be, s[0]);
        else if (s.empty() && !is_home() && !in_trash) dsf::show_props(win, be, path());
    }
    void quick_look() {
        if (dsf::quicklook_shown()) { dsf::quicklook_hide(); return; }
        auto s = selected_paths();
        if (s.size() != 1) return;
        dsf::quicklook_show(win, be, s[0], [this](const std::string &p) {
            struct stat st;
            if (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) open(p);
            else sk::work::run([p] { std::string err; core::apps::open_file(p, err); }, [] {});
        });
    }

    void load(bool keep_scroll = false) {
        (void)keep_scroll;
        std::string p = path();
        uint64_t my = ++gen;
        if (p == "home:") { watch_dir(p, false); all.clear(); shown.clear(); scanning = false; refresh_view(); return; }
        if (p.compare(0, 7, "search:") == 0) { watch_dir(p, false); run_search(p, my); return; }
        watch_dir(p, p != core::TRASH_URL);
        scanning = true;
        refresh_view();
        auto sc = std::make_shared<fui::Scan>();
        auto items = std::make_shared<std::vector<fui::Entry>>();
        bool trash = p == core::TRASH_URL, hid = hidden;
        sk::work::run([=, this] { if (trash) *items = fui::list_trash(""); else *sc = fui::scan_dir(p, hid); },
                      [=, this] {
                          if (my != gen) return;
                          scanning = false;
                          if (trash) all = std::move(*items);
                          else {
                              if (!sc->isdir) { win->toast(repl(tr("“%s” 폴더를 찾을 수 없어요"), "%s", p), "info"); go_back_after_fail(); return; }
                              if (!sc->err.empty()) win->toast(sc->err, "info");
                              all = std::move(sc->items);
                          }
                          apply_filter();
                      });
    }
    void go_back_after_fail() {
        auto &t = tabs[size_t(cur)];
        t.path = t.back.empty() ? "home:" : t.back.back();
        if (!t.back.empty()) t.back.pop_back();
        load();
    }
    void open(const std::string &p0, bool push = true) {
        std::string p = p0;
        if (p != "home:" && p != core::TRASH_URL) {
            char buf[4096];
            if (!p.empty() && p[0] == '~') p = home_dir() + p.substr(1);
            if (realpath(p.c_str(), buf)) p = buf;
        }
        auto &t = tabs[size_t(cur)];
        if (push && p != t.path) { t.back.push_back(t.path); t.fwd.clear(); }
        t.path = p;
        filter.clear();
        search->set_text("");
        select_after.clear();
        load();
    }
    void back() { auto &t = tabs[size_t(cur)]; if (t.back.empty()) return; t.fwd.push_back(t.path); t.path = t.back.back(); t.back.pop_back(); filter.clear(); search->set_text(""); load(); }
    void forward() { auto &t = tabs[size_t(cur)]; if (t.fwd.empty()) return; t.back.push_back(t.path); t.path = t.fwd.back(); t.fwd.pop_back(); filter.clear(); search->set_text(""); load(); }
    void up() { std::string q = parent_of(path()); if (!q.empty()) open(q); }
    void new_tab(const std::string &p) { tabs.push_back(Tab{}); cur = int(tabs.size()) - 1; open(p, false); }
    void close_tab(int i) {
        if (tabs.size() <= 1) { win->close(); return; }
        tabs.erase(tabs.begin() + i);
        if (cur >= (int)tabs.size()) cur = int(tabs.size()) - 1;
        else if (i < cur) cur--;
        load();
    }
    void switch_tab(int i) { if (i < 0 || i >= (int)tabs.size()) return; cur = i; filter.clear(); search->set_text(""); load(); }
    void set_sort(const std::string &k) {
        if (k == sort_key) desc = !desc; else { sort_key = k; desc = false; }
        save_conf(); apply_filter();
    }

    // ---- activating
    void activate(int i) {
        if (i < 0 || i >= (int)shown.size()) return;
        const auto &e = shown[size_t(i)];
        if (in_trash) return;
        if (e.dir) { open(e.path); return; }
        sk::work::run([p = e.path] { std::string err; core::apps::open_file(p, err); }, [] {});
    }
    static std::string search_base(const std::string &p) {
        std::string r = p.substr(7);
        return r.substr(0, r.find('\x1f'));
    }
    void start_search(std::string text) {
        while (!text.empty() && isspace((unsigned char)text.back())) text.pop_back();
        size_t a = 0;
        while (a < text.size() && isspace((unsigned char)text[a])) a++;
        text = core::lower_ascii(text.substr(a));
        if (text.empty()) return;
        std::string cur_p = path(), base = cur_p;
        if (cur_p.compare(0, 7, "search:") == 0) base = search_base(cur_p);
        else if (cur_p == "home:" || cur_p == core::TRASH_URL) base = home_dir();
        auto &t = tabs[size_t(cur)];
        if (cur_p.compare(0, 7, "search:") != 0) { t.back.push_back(cur_p); t.fwd.clear(); }
        t.path = "search:" + base + "\x1f" + text;
        filter.clear();
        load();
    }
    void run_search(const std::string &p, uint64_t my) {
        std::string rest = p.substr(7);
        size_t k = rest.find('\x1f');
        std::string base = rest.substr(0, k), text = k == std::string::npos ? "" : rest.substr(k + 1);
        scanning = true;
        refresh_view();
        auto res = std::make_shared<std::vector<fui::Entry>>();
        bool hid = hidden;
        sk::work::run([=, this] { *res = fui::search_tree(base, text, hid, [&] { return gen != my; }); },
                      [=, this] {
                          if (my != gen) return;
                          scanning = false;
                          all = std::move(*res);
                          apply_filter();
                      });
    }
    void open_with_menu(const std::string &path, float x, float y) {
        auto list = std::make_shared<std::vector<core::apps::App>>();
        sk::work::run([=] { *list = core::apps::open_with(path); }, [=, this] {
            std::vector<MenuItem> m;
            for (auto &a : *list) {
                MenuItem it; it.text = a.name; it.glyph = "";
                it.fn = [this, id = a.id, path] {
                    std::string id2 = id, path2 = path;
                    sk::work::run([=] { std::string err; core::apps::launch_with(id2, {path2}, err); }, [] {});
                };
                m.push_back(it);
            }
            if (m.empty()) {
                std::string err;
                if (!core::apps::choose_app(path, err)) win->toast(err, "info");
                return;
            }
            m.push_back(MenuItem::sep());
            MenuItem other;
            other.text = tr("다른 앱 선택…");
            other.glyph = "folder-open";
            other.fn = [this, path] {
                std::string err;
                if (!core::apps::choose_app(path, err)) win->toast(err, "info");
            };
            m.push_back(std::move(other));
            Menu::popup(win, x, y, m, 220);
        });
    }
    static bool is_archive(const std::string &name) {
        std::string n = core::lower_ascii(name);
        for (const char *e : {".zip", ".tar", ".tgz", ".gz", ".bz2", ".xz", ".7z"}) if (core::ends(n, e)) return true;
        return false;
    }
    void open_selected() {
        auto s = selected_paths();
        if (s.size() == 1) {
            for (size_t i = 0; i < shown.size(); i++) if (shown[i].path == s[0]) { activate(int(i)); return; }
        } else for (auto &p : s) sk::work::run([p] { std::string err; core::apps::open_file(p, err); }, [] {});
    }

    // ---- operations
    void finish(const core::OpResult &r) {
        if (!r.error.empty()) win->toast(r.error, "info");
        else if (!r.card_title.empty()) show_card(r.card_title + (r.card_text.empty() ? "" : "  " + r.card_text), tr("되돌리기"), [this] { hide_card(); do_undo(); }, false);
        else if (!r.message.empty()) win->toast(r.message, "info");
        if (!r.select.empty()) select_after = r.select;
        load();
    }
    void run_op(std::function<core::OpResult()> fn) {
        if (!ops.try_begin()) { win->toast(core::Ops::busy_text(), "info"); return; }
        auto res = std::make_shared<core::OpResult>();
        sk::work::run([=, this] { *res = fn(); }, [=, this] { ops.end(); finish(*res); });
    }
    void do_trash() {
        auto s = selected_paths();
        if (s.empty() || in_trash) return;
        std::string folder = path();
        run_op([=, this] { return ops.trash(s, folder); });
    }
    void do_delete_forever(std::vector<std::string> s) {
        if (s.empty()) return;
        std::string text = s.size() == 1 ? repl(tr("“%1”을(를) 영구 삭제할까요? 되돌릴 수 없어요."), "%1", core::display_name(s[0]))
                                         : repl(tr("항목 %1개를 영구 삭제할까요? 되돌릴 수 없어요."), "%1", std::to_string(s.size()));
        Dialog::open(win, tr("영구 삭제"), text, {tr("취소"), tr("영구 삭제")},
                     [this, s](int i) { if (i == 1) run_op([=, this] { return ops.delete_forever(s); }); }, 1, 0);
    }
    void do_restore() { auto s = selected_paths(); if (!s.empty()) run_op([=, this] { return ops.restore(s); }); }
    void do_empty_trash() {
        Dialog::open(win, tr("휴지통 비우기"), repl(tr("휴지통의 항목 %1개를 모두 영구 삭제할까요? 되돌릴 수 없어요."), "%1", std::to_string(all.size())),
                     {tr("취소"), tr("비우기")}, [this](int i) { if (i == 1) run_op([=, this] { return ops.empty_trash(); }); }, 1, 0);
    }
    void do_undo() { run_op([=, this] { return ops.undo(); }); }
    void do_copy(bool cut) {
        auto s = selected_paths();
        if (s.empty() || in_trash) return;
        clip_paths(s, cut);
    }
    void clip_paths(const std::vector<std::string> &s, bool cut) {
        clip = s; clip_cut = cut;
        std::string uris, text;
        for (auto &p : s) { uris += uri_encode(p) + "\r\n"; text += (text.empty() ? "" : "\n") + p; }
        std::string gn = std::string(cut ? "cut" : "copy");
        for (auto &p : s) gn += "\n" + uri_encode(p);
        Wl::get().set_clipboard_items({{"text/uri-list", uris}, {"x-special/gnome-copied-files", gn},
                                       {"application/x-kde-cutselection", cut ? "1" : "0"}, {"text/plain;charset=utf-8", text}});
        win->toast(repl(cut ? tr("항목 %d개를 잘라냈어요") : tr("항목 %d개를 복사했어요"), "%d", std::to_string(s.size())), "info");
        update_status();
    }
    void do_paste() {
        if (in_trash || is_home()) return;
        std::string dst = path();
        Wl::get().paste_mime({"x-special/gnome-copied-files", "text/uri-list"}, [this, dst](const std::string &mime, const std::string &data) {
            std::vector<std::string> paths;
            bool cut = false;
            size_t i = 0;
            std::string d = data;
            if (mime == "x-special/gnome-copied-files") {
                size_t nl = d.find('\n');
                cut = d.compare(0, 3, "cut") == 0;
                i = nl == std::string::npos ? d.size() : nl + 1;
            } else cut = clip_cut && !clip.empty();
            while (i < d.size()) {
                size_t e = d.find_first_of("\r\n", i);
                std::string line = d.substr(i, e == std::string::npos ? std::string::npos : e - i);
                if (line.compare(0, 7, "file://") == 0) paths.push_back(uri_decode(line));
                if (e == std::string::npos) break;
                i = e + 1;
            }
            if (!paths.empty()) transfer(paths, dst, !cut);
            if (cut && !paths.empty()) clip.clear();
        });
    }
    // conflict answers cross threads: the worker waits on cv, the dialog sets the answer on the loop thread
    struct Answer { std::mutex mu; std::condition_variable cv; bool ready = false; core::Choice choice = core::Choice::Cancel; bool all = false; };
    void transfer(std::vector<std::string> paths, const std::string &dst, bool copy) {
        auto ans = std::make_shared<Answer>();
        if (!ops.try_begin()) { win->toast(core::Ops::busy_text(), "info"); return; }
        auto job = std::shared_ptr<core::Job>(ops.make_job(std::move(paths), dst, copy,
            [this, ans, copy](const core::Conflict &k) {
                {
                    std::lock_guard<std::mutex> lk(ans->mu);
                    ans->ready = false;
                }
                sk::work::run([] {}, [this, ans, k, copy] { ask_conflict(ans, k, copy); });
                std::unique_lock<std::mutex> lk(ans->mu);
                ans->cv.wait(lk, [&] { return ans->ready; });
                return std::pair<core::Choice, bool>{ans->choice, ans->all};
            },
            [this](const core::Job &j) {
                core::JobCard card = core::Ops::job_card(j);
                sk::work::run([] {}, [this, card] { job_progress(card); });
            }).release());
        if (!job) { ops.end(); return; }
        job_ = job;
        auto res = std::make_shared<core::OpResult>();
        sk::work::run([=, this] { *res = ops.run_job(*job); }, [=, this] { ops.end(); job_.reset(); hide_card(); finish(*res); });
    }
    void show_card(const std::string &text, const std::string &btn, std::function<void()> fn, bool progress, float frac = 0) {
        card_l->set_text(text);
        card_bar->visible = progress;
        card_bar->indeterminate = progress && frac <= 0;
        if (progress && frac > 0) card_bar->set_value(frac);
        card_btn->set_text(btn); card_btn->visible = !btn.empty();
        card_cancel = std::move(fn);
        card_wrap->visible = true;
        win->request_layout();
        if (card_timer >= 0) Loop::get().cancel(card_timer);
        card_timer = -1;
        if (!progress) card_timer = Loop::get().after(8000, [this] { card_timer = -1; card_wrap->visible = false; win->request_layout(); });
    }
    void hide_card() { if (card_timer >= 0) Loop::get().cancel(card_timer); card_timer = -1; card_wrap->visible = false; win->request_layout(); }
    void job_progress(const core::JobCard &c) {
        if (!c.active || !job_) return;
        show_card(c.title + (c.detail.empty() ? "" : "  ·  " + c.detail), tr("취소"), [this] { if (job_) job_->cancel = true; }, true, float(c.fraction));
    }
    void ask_conflict(std::shared_ptr<Answer> ans, const core::Conflict &k, bool copy) {
        core::ConflictText t = core::Ops::conflict_text(k, copy);
        std::string text = repl(repl(tr("“%1”에 “%2”이(가) 이미 있어요. 어떻게 할까요?"), "%1", t.where), "%2", t.name);
        text += "\n\n" + tr("복사할 항목") + ": " + t.src_text + "\n" + tr("기존 항목") + ": " + t.dst_text;
        auto *cb = new CheckBox(t.more > 0 ? repl(tr("남은 충돌 %1개에도 똑같이 적용"), "%1", std::to_string(t.more)) : tr("모두에 적용"));
        auto done = [ans, cb](int i) {
            std::lock_guard<std::mutex> lk(ans->mu);
            static const core::Choice map[] = {core::Choice::Overwrite, core::Choice::Skip, core::Choice::Keep, core::Choice::Cancel};
            ans->choice = i >= 0 && i < 4 ? map[i] : core::Choice::Cancel;
            ans->all = cb->checked() && ans->choice != core::Choice::Cancel;
            ans->ready = true;
            ans->cv.notify_all();
        };
        Dialog::open(win, t.is_dir ? tr("같은 이름의 폴더가 있어요") : tr("같은 이름의 파일이 있어요"), text,
                     {t.is_dir ? tr("합치기") : tr("덮어쓰기"), tr("건너뛰기"), tr("둘 다 유지"), tr("취소")}, done, 0, 3, cb);
    }
    std::shared_ptr<core::Job> job_;

    // files dropped on a folder row / sidebar item / the open folder: our own drag moves, one from outside copies
    void drop_into(std::vector<std::string> ps, std::string dst) {
        if (dst.empty()) { if (in_trash || is_home()) return; dst = path(); }
        bool internal = ps == dragging;
        dragging.clear();
        std::vector<std::string> use;
        for (auto &p : ps) {
            if (p == dst || (dst.size() > p.size() && dst.compare(0, p.size(), p) == 0 && dst[p.size()] == '/')) continue;   // onto itself or into itself
            if (parent_of(p) == dst) continue;                                                                                // already there: dropping into the same folder does nothing
            use.push_back(p);
        }
        if (!use.empty()) transfer(use, dst, !internal);
    }
    void new_item(bool folder) {
        std::string dir = path();
        if (in_trash || is_home()) return;
        auto res = std::make_shared<std::pair<std::string, std::string>>();
        sk::work::run([=, this] { std::string err; res->first = ops.new_item(dir, folder, err); res->second = err; },
                      [=, this] {
                          if (!res->second.empty()) { win->toast(res->second, "info"); return; }
                          select_after = res->first; rename_after = res->first;
                          load();
                      });
    }
    void rename_to(const std::string &p, const std::string &nn) {
        if (nn.empty() || nn == p.substr(p.rfind('/') + 1)) return;
        auto res = std::make_shared<std::pair<std::string, std::string>>();
        sk::work::run([=, this] { std::string err; res->first = ops.rename(p, nn, err); res->second = err; },
                      [=, this] {
                          if (!res->second.empty()) { win->toast(res->second, "info"); return; }
                          select_after = res->first;
                          load();
                      });
    }
    // rename on the row itself; a dialog when the item is not in the visible list
    void rename_inline(const std::string &p) {
        int idx = -1;
        for (size_t i = 0; i < shown.size(); i++) if (shown[i].path == p) { idx = int(i); break; }
        if (idx < 0 || is_home() || in_trash) { rename_dialog(p); return; }
        ListView *v = view();
        v->reveal_row(idx);
        Rect r = v->row_rect(idx);
        auto *ov = new RenameOverlay;
        if (grid) ov->target = {r.x + 2, r.y + 58, r.w - 4, 30};
        else ov->target = {r.x + 42, r.y + 1, std::max(120.f, ListHeader::name_w(r.w) - 36), r.h - 2};
        ov->tf->set_text(p.substr(p.rfind('/') + 1));
        ov->tf->select_all();
        ov->done = [this, p](bool ok, std::string nn) { if (ok) rename_to(p, nn); };
        ov->tf->submitted = [ov] { ov->finish(true); };
        win->push_overlay(ov);
        win->set_focus(ov->tf);
    }
    void rename_dialog(const std::string &p) {
        auto *tf = new TextField("", {});
        tf->set_text(p.substr(p.rfind('/') + 1));
        tf->select_all();
        auto *dlg = Dialog::open(win, tr("이름 바꾸기"), "", {tr("취소"), tr("확인")}, [this, p, tf](int i) {
            if (i == 1) rename_to(p, tf->text());
        }, 1, 0, tf);
        win->set_focus(tf); tf->submitted = [dlg] { dlg->finish(1); };
    }
    void do_rename() { auto s = selected_paths(); if (s.size() == 1 && !in_trash) rename_inline(s[0]); }

    // ---- menus
    void context_menu(int i, float x, float y) {
        std::vector<MenuItem> m;
        auto item = [](std::string text, std::string glyph, std::function<void()> fn, std::string sc = {}, bool danger = false) {
            MenuItem it; it.text = std::move(text); it.glyph = std::move(glyph); it.fn = std::move(fn); it.shortcut = std::move(sc); it.danger = danger; return it;
        };
        if (i >= 0 && i < (int)shown.size() && !is_home()) {
            const auto &e = shown[size_t(i)];
            if (in_trash) {
                m.push_back(item(tr("되돌리기"), "rotate-ccw", [this] { do_restore(); }));
                m.push_back(item(tr("영구 삭제"), "trash", [this] { do_delete_forever(selected_paths()); }, "Shift+Del", true));
            } else {
                m.push_back(item(tr("열기"), "folder-open", [this] { open_selected(); }));
                if (e.dir) m.push_back(item(tr("새 탭에서 열기"), "plus", [this, p = e.path] { new_tab(p); }));
                if (e.dir) m.push_back(item(tr("사이드바에 고정"), "pin", [this, p = e.path] { pin(p); }));
                m.push_back(MenuItem::sep());
                m.push_back(item(tr("잘라내기"), "scissors", [this] { do_copy(true); }, "Ctrl+X"));
                m.push_back(item(tr("복사"), "copy", [this] { do_copy(false); }, "Ctrl+C"));
                m.push_back(item(tr("이름 바꾸기"), "rename", [this] { do_rename(); }, "F2"));
                if (!e.dir) m.push_back(item(tr("연결 프로그램…"), "folder-open", [this, p = e.path, x, y] { open_with_menu(p, x, y); }));
                if (sel_count() == 1 && is_archive(e.name)) m.push_back(item(tr("여기에 압축 풀기"), "folder-open", [this, p = e.path] { run_op([=, this] { return ops.extract(p); }); }));
                m.push_back(item(tr("ZIP 파일로 압축"), "archive", [this] { auto s = selected_paths(); std::string d = parent_of(s[0]); run_op([=, this] { return ops.compress(s, d); }); }));
                m.push_back(item(tr("경로 복사"), "link", [this, p = e.path] { Wl::get().set_clipboard(p); win->toast(tr("경로를 복사했어요"), "info"); }));
                m.push_back(item(tr("속성"), "info", [this] { props(); }, "Alt+Enter"));
                m.push_back(MenuItem::sep());
                m.push_back(item(tr("휴지통으로 이동"), "trash", [this] { do_trash(); }, "Delete", true));
            }
        } else if (!is_home()) {
            if (in_trash) m.push_back(item(tr("휴지통 비우기"), "trash", [this] { do_empty_trash(); }, "", true));
            else {
                m.push_back(item(tr("붙여넣기"), "clipboard", [this] { do_paste(); }, "Ctrl+V"));
                m.push_back(MenuItem::sep());
                m.push_back(item(tr("새로 만들기"), "plus", [this, x, y] { new_menu(x, y); }));
                m.push_back(item(tr("터미널에서 열기"), "terminal", [this] { std::string d = path(); sk::work::run([d] { std::string e; core::apps::open_terminal(d, e); }, [] {}); }));
                m.push_back(item(tr("모두 선택"), "list", [this] { view()->select_all(); }, "Ctrl+A"));
            }
        }
        if (!m.empty()) Menu::popup(win, x, y, m);
    }
    void new_menu(float x, float y) {
        MenuItem a; a.text = tr("폴더"); a.glyph = "folder-plus"; a.fn = [this] { new_item(true); };
        MenuItem b; b.text = tr("텍스트 문서"); b.glyph = "file-plus"; b.fn = [this] { new_item(false); };
        Menu::popup(win, x, y, {a, b}, 180);
    }
    void sort_menu(float x, float y) {
        std::vector<MenuItem> m;
        const std::pair<const char *, std::string> keys[] = {{"name", tr("이름")}, {"date", tr("수정한 날짜")}, {"type", tr("유형")}, {"size", tr("크기")}};
        for (auto &k : keys) {
            MenuItem it; it.text = k.second; it.checkable = true; it.checked = sort_key == k.first;
            it.fn = [this, key = std::string(k.first)] { sort_key = key; save_conf(); apply_filter(); };
            m.push_back(it);
        }
        m.push_back(MenuItem::sep());
        MenuItem a; a.text = tr("오름차순"); a.checkable = true; a.checked = !desc; a.fn = [this] { desc = false; save_conf(); apply_filter(); };
        MenuItem d; d.text = tr("내림차순"); d.checkable = true; d.checked = desc; d.fn = [this] { desc = true; save_conf(); apply_filter(); };
        m.push_back(a); m.push_back(d);
        Menu::popup(win, x, y, m, 180);
    }
    void more_menu(float x, float y) {
        MenuItem h; h.text = tr("숨김 항목"); h.checkable = true; h.checked = hidden; h.fn = [this] { hidden = !hidden; save_conf(); load(); };
        MenuItem t; t.text = tr("터미널에서 열기"); t.glyph = "terminal"; t.fn = [this] { std::string d = path(); sk::work::run([d] { std::string e; core::apps::open_terminal(d, e); }, [] {}); };
        MenuItem u; u.text = tr("실행 취소"); u.glyph = "undo"; u.enabled = ops.can_undo(); u.fn = [this] { do_undo(); };
        MenuItem e; e.text = tr("휴지통"); e.glyph = "trash"; e.fn = [this] { open(core::TRASH_URL); };
        Menu::popup(win, x, y, {u, MenuItem::sep(), h, t, MenuItem::sep(), e}, 200);
    }
    void pin(const std::string &p) {
        if (std::find(pinned.begin(), pinned.end(), p) == pinned.end()) pinned.push_back(p);
        save_conf(); rebuild_sidebar();
        win->toast(repl(tr("“%s”을(를) 사이드바에 고정했어요"), "%s", core::display_name(p)), "pin");
    }
    bool is_pinned(const std::string &p) const { return std::find(pinned.begin(), pinned.end(), p) != pinned.end(); }
    void unpin(const std::string &p) {
        pinned.erase(std::remove(pinned.begin(), pinned.end(), p), pinned.end());
        save_conf(); rebuild_sidebar();
    }

    // ---- sidebar
    std::vector<std::pair<std::string, NavItem *>> side_items;
    void side_selection() { for (auto &[p, it] : side_items) it->set_selected(p == path()); }
    void rebuild_sidebar() {
        auto *col = new Box(Box::Column, 2);
        col->padding(8, 8);
        side_items.clear();
        auto nav = [&](const std::string &text, const std::string &glyph, const std::string &p, bool folder_icon, std::function<void(float, float)> ctx = {}) {
            auto *it = col->add<SideItem>(text, glyph, [this, p] { open(p); }); if (p != "home:" && p != core::TRASH_URL) it->drop_to = [this, p](const std::vector<std::string> &ps) { drop_into(ps, p); }; it->ctx = [this, p, pin_ = is_pinned(p), ctx](float, float) { if (pin_) { MenuItem u; u.text = tr("고정 해제"); u.glyph = "pin"; u.fn = [this, p] { unpin(p); }; Menu::popup(win, win->mouse_x(), win->mouse_y(), {u}, 180); } else if (ctx) ctx(0, 0); };
            if (folder_icon && !folder_svg().empty()) it->icon = folder_svg();
            it->selected = p == path();
            side_items.push_back({p, it});
            (void)ctx;
            return it;
        };
        nav(tr("홈"), "home", "home:", false);
        std::vector<std::string> pins;
        for (auto &p : pinned) if (access(p.c_str(), F_OK) == 0) pins.push_back(p);
        if (!pins.empty()) {
            col->add<SectionHeader>(tr("고정됨"), "", true);
            for (auto &p : pins) nav(core::display_name(p), "", p, true);
        }
        col->add<SectionHeader>(tr("즐겨찾기"), "", true);
        for (auto &s : core::specials()) nav(s.name, "", s.path, true);
        col->add<SectionHeader>(tr("드라이브"), "", true);
        nav(tr("이 컴퓨터"), "drive", "/", false);
        for (auto &d : drives) {
            auto *it = col->add<SideItem>(d.name, "drive", [this, d] { open_drive(d); }); if (d.mounted) it->drop_to = [this, d](const std::vector<std::string> &ps) { drop_into(ps, d.path); }; it->ctx = [this, d](float, float) { drive_menu(d.path); };
            if (!d.mounted) it->enabled = true;
            if (d.mounted) { it->selected = d.path == path(); side_items.push_back({d.path, it}); }
        }
        col->add<Spacer>(8, 0);
        nav(tr("휴지통"), "trash", core::TRASH_URL, false);
        side->set_content(col);
        win->request_layout();
    }
    void drive_menu(const std::string &p) {
        float x = win->mouse_x(), y = win->mouse_y();
        std::vector<MenuItem> m;
        MenuItem o; o.text = tr("열기"); o.glyph = "folder-open"; o.fn = [this, p] { open(p); };
        MenuItem pr; pr.text = tr("속성"); pr.glyph = "info"; pr.fn = [this, p] { dsf::show_drive_props(win, p); };
        m = {o, pr};
        for (auto &d : drives) if (d.path == p && d.mounted && d.removable) {
            MenuItem ej; ej.text = tr("꺼내기"); ej.glyph = "upload"; ej.fn = [this, p] {
                auto res = std::make_shared<core::drives::EjectResult>(); auto lst = drives;
                sk::work::run([=] { *res = core::drives::eject(p, lst); }, [=, this] { win->toast(res->ok ? res->message : res->error, "info"); mon.refresh(); });
            };
            m.push_back(ej);
        }
        Menu::popup(win, x, y, m, 180);
    }
    void open_drive(const core::drives::Drive &d) {
        if (d.mounted) { open(d.path); return; }
        auto res = std::make_shared<core::drives::MountResult>();
        sk::work::run([=, this] { *res = core::drives::mount(d.device); },
                      [=, this] { if (res->ok) open(res->mount_point); else win->toast(res->error, "info"); });
    }

    // ---- painting of items
    void paint_entry_icon(Canvas &c, const fui::Entry &e, const Rect &r, bool big) {
        auto ready = [this] { win->request_layout(); view()->update(); };
        if (e.dir) { draw_folder(c, r, [this] { view()->update(); }); return; }
        if (e.image && thumbs) {
            auto t = thumbs->url(e.path, big);
            if (!t.file.empty()) {
                int px = int(r.w * c.scale() + .5f);
                if (auto img = picture::cached(t.file, px, px, picture::Fit::Fit, [this] { view()->update(); })) {
                    if (img->img) {
                        float iw = float(img->w()) / c.scale(), ih = float(img->h()) / c.scale();
                        float k = std::min(r.w / std::max(1.f, iw), r.h / std::max(1.f, ih));
                        if (k > 1) k = 1;
                        Rect d{r.x + (r.w - iw * k) / 2, r.y + (r.h - ih * k) / 2, iw * k, ih * k};
                        c.image_scaled(img->img, d);
                        return;
                    }
                }
            }
        }
        (void)ready;
        draw_icon(c, e.icon, r);
    }
    void build(Window *w);
    void wire(ListView *lv);
    bool begin_drag(int i);
    void edit_address();
    bool on_key(const KeyEvent &e);
    void start();
};

void FilesApp::build(Window *w) {
    win = w;
    auto *root = column(0);
    // tabs
    tabstrip = root->add<TabStrip>();
    tabstrip->tabs = {{tr("홈"), "", ""}};
    tabstrip->activated = [this](int i) { switch_tab(i); };
    tabstrip->close_requested = [this](int i) { close_tab(i); };
    tabstrip->add_requested = [this] { new_tab("home:"); };
    tabstrip->move_requested = [this](int from, int to) {
        if (from < 0 || to < 0 || from >= (int)tabs.size() || to >= (int)tabs.size()) return;
        Tab t = tabs[size_t(from)]; tabs.erase(tabs.begin() + from); tabs.insert(tabs.begin() + to, t);
        if (cur == from) cur = to;
        update_chrome();
    };
    // navigation row
    auto *nav = root->add<Box>(Box::Row, 4);
    nav->padding(6, 10);
    nav->fixed_h = 42;
    b_back = nav->add<IconButton>("arrow-left", [this] { back(); }, tr("뒤로 (Alt+←)"));
    b_fwd = nav->add<IconButton>("arrow-right", [this] { forward(); }, tr("앞으로 (Alt+→)"));
    b_up = nav->add<IconButton>("arrow-up", [this] { up(); }, tr("위로 (Alt+↑)"));
    nav->add<IconButton>("refresh", [this] { load(); }, tr("새로 고침 (F5)"));
    auto *addr_stack = nav->add<Stack>();
    addr_stack->stretch = 1;
    addr_stack->fixed_h = 30;
    crumbs = addr_stack->add<Crumbs>();
    crumbs->go = [this](const std::string &p) { open(p); };
    addr = addr_stack->add<TextField>("", std::function<void(const std::string &)>{});
    addr->visible = false;
    addr->radius = TT::rSm;
    crumbs->edit = [this] { edit_address(); };
    addr->submitted = [this] { if (!addr->visible) return; std::string p = addr->text(); addr->visible = false; crumbs->visible = true; if (!p.empty()) open(p); win->request_layout(); };
    search = nav->add<TextField>(tr("검색"), [this](const std::string &t) {
        filter = t; apply_filter();                       // the shown folder narrows at once; the search of the subfolders follows after a pause
        if (search_timer >= 0) Loop::get().cancel(search_timer);
        search_timer = Loop::get().after(450, [this] {
            search_timer = -1;
            std::string cur_p = path(), txt = search->text();
            bool in_search = cur_p.compare(0, 7, "search:") == 0;
            bool blank = txt.find_first_not_of(" \t") == std::string::npos;
            if (blank) { if (in_search) { std::string b = search_base(cur_p); auto &tb = tabs[size_t(cur)]; tb.path = b; filter.clear(); load(); } return; }
            if (cur_p == core::TRASH_URL) return;
            start_search(txt);
        });
    });
    search->glyph = "search";
    search->clearable = true;
    search->fixed_w = 240;
    search->submitted = [this] { start_search(search->text()); };
    // command bar
    cmdbar = root->add<Box>(Box::Row, 4);
    cmdbar->padding(0, 10);
    cmdbar->fixed_h = 42;
    btn_new = cmdbar->add<Button>(tr("새로 만들기"), nullptr);
    btn_new->glyph = "plus";
    btn_new->variant = Button::Accent;
    btn_new->clicked = [this] { auto r = btn_new->rect; new_menu(r.x, r.y + r.h + 4); };
    normal_btns = cmdbar->add<Box>(Box::Row, 2);
    b_cut = normal_btns->add<IconButton>("scissors", [this] { do_copy(true); }, tr("잘라내기 (Ctrl+X)"));
    b_copy = normal_btns->add<IconButton>("copy", [this] { do_copy(false); }, tr("복사 (Ctrl+C)"));
    b_paste = normal_btns->add<IconButton>("clipboard", [this] { do_paste(); }, tr("붙여넣기 (Ctrl+V)"));
    b_ren = normal_btns->add<IconButton>("rename", [this] { do_rename(); }, tr("이름 바꾸기 (F2)"));
    b_del = normal_btns->add<IconButton>("trash", [this] { do_trash(); }, tr("휴지통으로 이동 (Delete)"));
    trash_btns = cmdbar->add<Box>(Box::Row, 6);
    auto *rb = trash_btns->add<Button>(tr("되돌리기"), [this] { do_restore(); });
    rb->glyph = "rotate-ccw";
    auto *db = trash_btns->add<Button>(tr("영구 삭제"), [this] { do_delete_forever(selected_paths()); });
    db->glyph = "trash"; db->variant = Button::Danger;
    auto *eb = trash_btns->add<Button>(tr("비우기"), [this] { do_empty_trash(); });
    eb->glyph = "trash";
    cmdbar->add<Spacer>(0, 1);
    auto *sb = cmdbar->add<Button>(tr("정렬"), nullptr);
    sb->glyph = "arrow-up-down"; sb->chevron = true; sb->variant = Button::Subtle;
    sb->clicked = [this, sb] { sort_menu(sb->rect.x, sb->rect.y + sb->rect.h + 4); };
    auto *mb = cmdbar->add<MoreButton>(tr("더 보기"));
    mb->clicked = [this, mb] { more_menu(mb->rect.x, mb->rect.y + mb->rect.h + 4); };
    auto *db2 = cmdbar->add<IconButton>("panel-right", [this] { details = !details; save_conf(); update_details(); win->request_layout(); }, tr("세부 정보 창"));
    (void)db2;
    // body
    auto *body = root->add<Box>(Box::Row, 0);
    body->stretch = 1;
    side = body->add<Scroll>();
    side->fixed_w = 220;
    body->add<Widget>()->fixed_w = 1;
    content = body->add<Box>(Box::Column, 0);
    content->stretch = 1;
    busy_bar = content->add<ProgressBar>(0);
    busy_bar->indeterminate = true;
    busy_bar->visible = false;
    auto *stack = content->add<Stack>();
    stack->stretch = 1;
    // list view (header + rows)
    list_box = stack->add<Box>(Box::Column, 0);
    header = list_box->add<ListHeader>();
    header->sort_by = [this](const std::string &k) { set_sort(k); };
    list = list_box->add<DropView<ListView>>();
    list->stretch = 1;
    list->multi = true;
    list->row_h = 30;
    list->pad_bottom = 8;
    list->count = [this] { return int(shown.size()); };
    list->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
        if (i >= (int)shown.size()) return;
        const auto &e = shown[size_t(i)];
        const auto &t = th();
        float o = e.hidden ? .6f : 1.f;
        Rect rr{r.x + 6, r.y, r.w - 12, r.h};
        if (st.selected) c.round(rr, TT::rSm, t.accentSoft());
        else if (st.hovered) c.round(rr, TT::rSm, t.hoverSoft());
        if (st.focused) c.border(rr, TT::rSm, 1.5f, t.accentBorder());
        if (drop_row == i) { c.round(rr, TT::rSm, t.accentSoft()); c.border(rr, TT::rSm, 1.5f, t.accentBorder()); }
        float x = r.x + 10;
        auto cw = ListHeader::colw(r.w);
        float nw = cw.name;
        paint_entry_icon(c, e, {x + 10, r.y + 6, 18, 18}, false);
        draw_text(c, e.name, 13, Weight::Normal, t.text1().with_alpha(o), x + 38, r.y, r.h, nw - 44);
        float cx = x + nw;
        if (cw.date > 0) { draw_text(c, e.mtime_text, 12, Weight::Normal, t.text2().with_alpha(o), cx + 10, r.y, r.h, cw.date - 20); cx += cw.date; }
        if (cw.type > 0) { draw_text(c, in_trash ? e.orig : e.kind, 12, Weight::Normal, t.text2().with_alpha(o), cx + 10, r.y, r.h, cw.type - 20); cx += cw.type; }
        if (cw.size > 0) draw_text(c, e.size_text, 12, Weight::Normal, t.text2().with_alpha(o), cx, r.y, r.h, cw.size - 14, true);
    };
    wire(list);
    // grid view
    gridv = stack->add<DropView<GridView>>();
    gridv->multi = true;
    gridv->cell_w = 96; gridv->cell_gap = 8;
    gridv->row_h = 96; gridv->gap = 8;
    gridv->pad_top = 4; gridv->pad_bottom = 8;
    gridv->count = [this] { return int(shown.size()); };
    gridv->tip_at = [this](int i) { return i >= 0 && i < (int)shown.size() ? shown[size_t(i)].name : std::string(); };
    gridv->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
        if (i >= (int)shown.size()) return;
        const auto &e = shown[size_t(i)];
        const auto &t = th();
        float o = e.hidden ? .6f : 1.f;
        if (st.selected) { c.round(r, TT::rMd, t.accentSoft()); c.border(r, TT::rMd, 1, t.accent.with_alpha(.30f)); }
        else if (st.hovered) c.round(r, TT::rMd, t.hoverSoft());
        if (st.focused) c.border(r, TT::rMd, 1.5f, t.accentBorder());
        if (drop_row == i) { c.round(r, TT::rMd, t.accentSoft()); c.border(r, TT::rMd, 1.5f, t.accentBorder()); }
        paint_entry_icon(c, e, {r.x + (r.w - 48) / 2, r.y + 10, 48, 48}, true);
        TextLayout l;
        l.set(e.name, 12, Weight::Normal, c.scale(), r.w - 8);
        float w = std::min(l.width(), r.w - 8);
        c.text(l, r.x + (r.w - w) / 2, r.y + 64 + l.ascent(), t.text1().with_alpha(o));
    };
    wire(gridv);
    auto setup_drop = [this](auto *v) {
        v->folder_at = [this](int i) { return (!in_trash && i >= 0 && i < (int)shown.size() && shown[size_t(i)].dir) ? shown[size_t(i)].path : std::string(); };
        v->dropped = [this](const std::vector<std::string> &ps, const std::string &dst) { drop_into(ps, dst); };
        v->over = [this](int i) { if (i != drop_row) { drop_row = i; list->update(); gridv->update(); } };
    };
    setup_drop(list);
    setup_drop(gridv);
    // home
    homev = stack->add<GridView>();
    homev->cell_w = 150; homev->cell_gap = 12;
    homev->row_h = 140; homev->gap = 12;
    homev->pad_top = 16; homev->pad_bottom = 16;
    homev->count = [] { return int(core::specials().size()); };
    homev->paint_row = [this](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
        const auto &sp = core::specials();
        if (i >= (int)sp.size()) return;
        const auto &t = th();
        c.round(r, TT::rMd, st.hovered ? t.cardHover() : t.card());
        c.border(r, TT::rMd, 1, t.rim());
        draw_folder(c, {r.x + (r.w - 56) / 2, r.y + 16, 56, 56}, [this] { homev->update(); });
        draw_glyph(c, sp[size_t(i)].glyph, r.x + r.w / 2, r.y + 16 + 28 + 5, 20, Color::rgb(0xFFFFFF), 1.8f);
        draw_text(c, sp[size_t(i)].name, 13, Weight::Medium, t.text1(), r.x + 8, r.y + 84, 20, r.w - 16);
        draw_text(c, sp[size_t(i)].path == home_dir() ? tr("내 폴더") : tr("내 파일"), 11, Weight::Normal, t.text2(), r.x + 8, r.y + 106, 18, r.w - 16);
    };
    homev->activated = [this](int i) { const auto &sp = core::specials(); if (i >= 0 && i < (int)sp.size()) open(sp[size_t(i)].path); };
    homepage = stack->add<dsf::HomePage>(be);
    homepage->navigate = [this](const std::string &p) { open(p); };
    homepage->open_file = [](const std::string &p) { sk::work::run([p] { std::string e; core::apps::open_file(p, e); }, [] {}); };
    homepage->open_drive = [this](const core::drives::Drive &d) { open_drive(d); };
    homepage->drive_menu = [this](const std::string &p) { drive_menu(p); };
    // empty state
    ebox = stack->add<Box>(Box::Column, 6);
    ebox->add<Spacer>(0, 0)->stretch = 1;
    empty_l = ebox->add<Label>("", 16, Weight::SemiBold);
    empty_l->halign = Align::Center;
    empty_s = ebox->add<Label>("", 13);
    empty_s->tone = Tone::Secondary;
    empty_s->halign = Align::Center;
    ebox->add<Spacer>(0, 0)->stretch = 1;
    ebox->visible = false;
    card_wrap = stack->add<Box>(Box::Column, 0);
    card_wrap->halign = Align::Center; card_wrap->valign = Align::End; card_wrap->pad[2] = 14;
    card_wrap->visible = false;
    card = card_wrap->add<Box>(Box::Row, 12);
    card->padding(10, 16); card->radius = TT::rMd; card->bg = th().popupBg();
    card_l = card->add<Label>("", 13);
    card_l->valign = Align::Center;
    card_bar = card->add<ProgressBar>(0); card_bar->fixed_w = 120; card_bar->valign = Align::Center;
    card_btn = card->add<Button>("", [this] { if (card_cancel) card_cancel(); });
    dpane = body->add<dsf::DetailsPane>(be);
    dpane->visible = false;
    dpane->open_requested = [this](const std::string &p) {
        struct stat st;
        if (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) open(p);
        else sk::work::run([p] { std::string err; core::apps::open_file(p, err); }, [] {});
    };
    dpane->toast = [this](const std::string &m) { win->toast(m, "info"); };
    dpane->rename_requested =[this](const std::string &p) { rename_inline(p); };
    dpane->more_requested = [this] { props(); };
    dpane->toast = [this](const std::string &t) { win->toast(t, "info"); };
    // status bar
    auto *sbar = root->add<Box>(Box::Row, 8);
    sbar->fixed_h = 28;
    sbar->padding(0, 14);
    status_l = sbar->add<Label>("", 12);
    status_l->tone = Tone::Secondary;
    status_l->valign = Align::Center;
    sbar->add<Spacer>(0, 1);
    drive_l = sbar->add<Label>("", 12);
    drive_l->tone = Tone::Secondary;
    drive_l->valign = Align::Center;
    drive_bar = sbar->add<ProgressBar>(0);
    drive_bar->fixed_w = 80;
    drive_bar->valign = Align::Center;
    b_list = sbar->add<IconButton>("list", [this] { grid = false; save_conf(); refresh_view(); }, tr("자세히"));
    b_grid = sbar->add<IconButton>("grid", [this] { grid = true; save_conf(); refresh_view(); }, tr("아이콘"));
    win->set_root(root);
}

void FilesApp::wire(ListView *lv) {
    lv->activated = [this](int i) { activate(i); };
    lv->context = [this](int i, float x, float y) { context_menu(i, x, y); };
    lv->selection_changed = [this] { update_status(); };
    lv->drag_start = [this](int i) { return begin_drag(i); };
}

void FilesApp::edit_address() {
    addr->set_text(path() == core::TRASH_URL ? "" : path() == "home:" ? home_dir() : path().compare(0, 7, "search:") == 0 ? search_base(path()) : path());
    addr->visible = true;
    crumbs->visible = false;
    win->request_layout();
    win->set_focus(addr);
    addr->select_all();
}

bool FilesApp::begin_drag(int i) {
    if (i < 0 || i >= (int)shown.size() || in_trash || is_home()) return false;
    auto s = selected_paths();
    if (std::find(s.begin(), s.end(), shown[size_t(i)].path) == s.end()) s = {shown[size_t(i)].path};
    std::string uris, text;
    for (auto &p : s) { uris += uri_encode(p) + "\r\n"; text += (text.empty() ? "" : "\n") + p; }
    dragging = s;
    Wl::get().start_drag(win, {{"text/uri-list", uris}, {"text/plain;charset=utf-8", text}});
    return true;
}

bool FilesApp::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    Widget *f = win->focused();
    bool typing = f && f->as_editable();
    if (e.sym == XKB_KEY_Escape && addr->visible) { addr->visible = false; addr->set_text(""); crumbs->visible = true; win->request_layout(); win->set_focus(view()); return true; }
    if (e.alt && !e.ctrl) {
        if (e.sym == XKB_KEY_Left) { back(); return true; }
        if (e.sym == XKB_KEY_Right) { forward(); return true; }
        if (e.sym == XKB_KEY_Up) { up(); return true; }
        if (e.sym == XKB_KEY_p) { details = !details; save_conf(); update_details(); win->request_layout(); return true; }
        if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) { props(); return true; }
    }
    if (dsf::quicklook_shown() && (e.sym == XKB_KEY_space || e.sym == XKB_KEY_Escape)) { dsf::quicklook_hide(); return true; }
    if (!e.ctrl && !e.alt && e.sym == XKB_KEY_space && !(win->focused() && win->focused()->as_editable())) { quick_look(); return true; }
    if (e.ctrl) {
        switch (e.sym) {
        case XKB_KEY_t: new_tab("home:"); return true;
        case XKB_KEY_w: close_tab(cur); return true;
        case XKB_KEY_Tab: switch_tab((cur + (e.shift ? (int)tabs.size() - 1 : 1)) % (int)tabs.size()); return true;
        case XKB_KEY_l: edit_address(); return true;
        case XKB_KEY_f: win->set_focus(search); return true;
        case XKB_KEY_h: hidden = !hidden; save_conf(); load(); return true;
        case XKB_KEY_N: new_item(true); return true;
        default: break;
        }
        if (!typing) switch (e.sym) {
            case XKB_KEY_c: do_copy(false); return true;
            case XKB_KEY_x: do_copy(true); return true;
            case XKB_KEY_v: do_paste(); return true;
            case XKB_KEY_z: do_undo(); return true;
            case XKB_KEY_a: if (!is_home()) view()->select_all(); return true;
            default: break;
        }
        return false;
    }
    if (typing) return false;
    switch (e.sym) {
    case XKB_KEY_F5: load(); return true;
    case XKB_KEY_F2: do_rename(); return true;
    case XKB_KEY_BackSpace: back(); return true;
    case XKB_KEY_Delete:
        if (e.shift || in_trash) do_delete_forever(selected_paths()); else do_trash();
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: open_selected(); return true;
    default: return false;
    }
}

void FilesApp::start() {
    load_conf();
    ino_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ino_fd >= 0)
        Loop::get().watch(ino_fd, EPOLLIN, [this](uint32_t) {
            char buf[4096];
            bool real = false; ssize_t n_;
            while ((n_ = read(ino_fd, buf, sizeof buf)) > 0)
                for (char *q = buf; q < buf + n_; ) { auto *ev = (inotify_event *)q; if (!(ev->mask & IN_IGNORED)) real = true; q += sizeof(inotify_event) + ev->len; }
            if (!real) return;
            if (ino_timer >= 0) return;
            ino_timer = Loop::get().after(300, [this] {
                ino_timer = -1;
                if (is_home() || in_trash || scanning) return;
                auto sel = selected_paths();               // the selection stays on its file when the list changes under it
                if (sel.size() == 1) select_after = sel[0];
                load();
            });
        });
    thumb_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    Loop::get().watch(thumb_fd, EPOLLIN, [this](uint32_t) { uint64_t n; if (read(thumb_fd, &n, 8) < 0) {} view()->update(); });
    thumbs = std::make_unique<core::thumbs::Thumbs>([this] { uint64_t one = 1; if (write(thumb_fd, &one, 8) < 0) {} });
    sk::work::run([] {}, [] {});   // make the worker queue's wake-up fd before any worker thread posts
    be.thumbs = thumbs.get();
    be.copy_text = [this](const std::string &t) { Wl::get().set_clipboard(t); };
    be.trash_one = [this](const std::string &p) { std::string folder = path(); run_op([=, this] { return ops.trash({p}, folder); }); };
    be.set_clipboard = [this](const std::vector<std::string> &v, bool cut) { clip_paths(v, cut); };
    rebuild_sidebar();
    mon.start([this](const std::vector<core::drives::Drive> &l) {
        sk::work::run([] {}, [this, l] { drives = l; be.drives = l; rebuild_sidebar(); if (homepage && is_home()) homepage->refresh(); });
    });
    open(start_path.empty() ? tabs[0].path : start_path, false);
    Loop::get().after(400, [this] { thumbs->started(); });
}

} // namespace

int main(int argc, char **argv) {
    if (!app::init(argc, argv, nullptr)) return 1;
    int aw = 1280, ah = 800;                           // inside a small screen too (150 % on 1280x800)
    for (auto *o : Wl::get().outputs) if (o->lw > 0) { aw = o->lw; ah = o->lh; break; }
    auto *w = new Window(tr("파일 탐색기"), "org.delayos.Files", std::min(1100, aw - 60), std::min(700, ah - 60 - 48));
    w->set_min_size(std::min(640, aw - 40), std::min(420, ah - 60 - 48));
    auto *a = new FilesApp;
    g_app = a;
    a->build(w);
    w->on_key = [a](const KeyEvent &e) { return a->on_key(e); };
    w->on_files_dropped = [a](const std::vector<std::string> &uris) {
        std::vector<std::string> ps;
        for (auto &u : uris) if (u.compare(0, 7, "file://") == 0) ps.push_back(uri_decode(u));
        if (!ps.empty() && !a->in_trash && !a->is_home()) a->transfer(ps, a->path(), true);
    };
    w->on_close = [a] { a->mon.stop(); return true; };
    // --properties <path>: the item's folder with its Properties dialog open (the native desktop's "Properties",
    // which opened Dolphin's dialog before: final ISO test G18)
    std::string props_of;
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--properties")) { props_of = argv[i + 1]; if (props_of.compare(0, 7, "file://") == 0) props_of = uri_decode(props_of); break; }
    if (!props_of.empty()) a->start_path = parent_of(props_of);
    for (int i = 1; i < argc && props_of.empty(); i++) {   // first non-option argument: a path, a file:// URL or trash:
        if (argv[i][0] == '-') continue;
        std::string s = argv[i];
        if (s.compare(0, 7, "file://") == 0) s = uri_decode(s);
        else if (s.compare(0, 6, "trash:") == 0) s = core::TRASH_URL;
        struct stat st;
        if (s != core::TRASH_URL && stat(s.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) s = parent_of(s);   // a file: show its folder
        a->start_path = s;
        break;
    }
    a->start();
    w->show();
    if (!props_of.empty()) Loop::get().after(250, [a, w, props_of] { dsf::show_props(w, a->be, props_of); });
    return app::run();
}
