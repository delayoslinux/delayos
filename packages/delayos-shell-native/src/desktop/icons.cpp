// 하는 일: 바탕 화면 아이콘 (예전 Folder View 대신). 바탕 화면 폴더(user-dirs.dirs 의 XDG_DESKTOP_DIR)의 항목을
//          주 모니터 왼쪽 위부터 위→아래 열로 놓아요. 아이콘 크기 48(큰)/32(보통)/22(작은), 이름 두 줄.
//          두 번 클릭/Enter = 열기(kioclient exec), Delete = 휴지통, 끌어서 옮기면 그 자리 기억(수동 배치),
//          자동 정렬이면 이름/크기/유형/날짜 순. 폴더가 바뀌면(파일 감시) 그때만 다시 읽어요.
//          라이브 USB 의 "DelayOS 설치" 아이콘(install-delayos.desktop)도 여기 보여요.
//          표면은 아이콘 열 너비만큼의 투명한 띠 하나라서(화면 전체가 아님) 메모리와 합성 비용이 작아요.
// 부르는 곳: desktop::start → icons_start. 메뉴는 ui/menu.h (S1) 가 있을 때 씀.
#include "core/config.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/log.h"
#include "core/loop.h"
#include "desktop/desktop.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "monitor/monitor.h"
#include "settings/fswatch.h"
#include "settings/settings.h"
#include "ui/popup.h"
#include "ui/surface.h"
#include "ui/theme.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <linux/input-event-codes.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>
#if __has_include("ui/menu.h")
#include "ui/menu.h"
#define DS_HAVE_MENU 1
#endif

namespace ds::desktop {
namespace {
constexpr const char *kRc = "delayosrc", *kGroup = "Desktop", *kPos = "delayos/desktop-positions";
constexpr float kLabel = theme::T::fsSmall, kLine = 16, kPad = 4;

std::string home() { const char *h = getenv("HOME"); return h ? h : ""; }

std::string trash_files() {
    const char *x = getenv("XDG_DATA_HOME");
    return (x && *x ? std::string(x) : home() + "/.local/share") + "/Trash/files";
}
bool trash_empty() {
    DIR *d = opendir(trash_files().c_str());
    if (!d) return true;
    bool empty = true;
    while (dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { empty = false; break; }
    closedir(d);
    return empty;
}

struct Entry {
    std::string file, path, label, icon;
    bool dir = false, desktop = false;
    long size = 0;
    time_t mtime = 0;
    int col = -1, row = -1;
    TextLayout l1, l2;
};

std::string desktop_dir() {
    std::string f = settings::config_dir() + "/user-dirs.dirs", d;
    if (FILE *fp = fopen(f.c_str(), "re")) {
        char line[1024];
        while (fgets(line, sizeof line, fp)) {
            if (strncmp(line, "XDG_DESKTOP_DIR=\"", 17)) continue;
            d = line + 17;
            d.erase(d.find('"') == std::string::npos ? d.size() : d.find('"'));
            if (!d.compare(0, 5, "$HOME")) d = home() + d.substr(5);
            break;
        }
        fclose(fp);
    }
    if (d.empty() || d == home()) d = home() + "/Desktop";
    return d;
}

// Name[ko_KR] / Name[ko] / Name and Icon= of a .desktop file (only the [Desktop Entry] group)
void read_desktop(Entry &e) {
    FILE *f = fopen(e.path.c_str(), "re");
    if (!f) return;
    std::string lang = i18n::lang(), full;
    if (const char *l = getenv("LANGUAGE"); l && *l) full.assign(l, strcspn(l, ":."));
    std::string name, lname, fname, empty_icon;
    char line[1024];
    bool in = false;
    while (fgets(line, sizeof line, f)) {
        size_t n = strcspn(line, "\r\n");
        line[n] = 0;
        if (line[0] == '[') { in = !strcmp(line, "[Desktop Entry]"); continue; }
        if (!in) continue;
        if (!strncmp(line, "Name=", 5)) name = line + 5;
        else if (!strncmp(line, "Icon=", 5)) e.icon = line + 5;
        else if (!strncmp(line, "EmptyIcon=", 10)) empty_icon = line + 10;
        else if (!strncmp(line, "Name[", 5)) {
            char *c = strchr(line, ']');
            if (!c || c[1] != '=') continue;
            std::string loc(line + 5, c);
            if (!full.empty() && loc == full) fname = c + 2;
            else if (loc == lang) lname = c + 2;
        }
    }
    fclose(f);
    e.label = !fname.empty() ? fname : !lname.empty() ? lname : !name.empty() ? name : e.file;
    if (!empty_icon.empty() && trash_empty()) e.icon = empty_icon;
}

const char *mime_icon(const Entry &e) {
    if (e.dir) return "folder";
    const char *x = strrchr(e.file.c_str(), '.');
    if (!x) return "text-x-generic";
    struct M { const char *ext, *icon; };
    static const M map[] = {
        {".png", "image-x-generic"}, {".jpg", "image-x-generic"}, {".jpeg", "image-x-generic"}, {".webp", "image-x-generic"},
        {".gif", "image-x-generic"}, {".svg", "image-svg+xml"}, {".txt", "text-plain"}, {".md", "text-markdown"},
        {".pdf", "application-pdf"}, {".mp3", "audio-x-generic"}, {".ogg", "audio-x-generic"}, {".flac", "audio-x-generic"},
        {".wav", "audio-x-generic"}, {".mp4", "video-x-generic"}, {".mkv", "video-x-generic"}, {".webm", "video-x-generic"},
        {".zip", "package-x-generic"}, {".7z", "package-x-generic"}, {".gz", "package-x-generic"}, {".xz", "package-x-generic"},
        {".zst", "package-x-generic"}, {".rar", "package-x-generic"}, {".exe", "application-x-ms-dos-executable"},
        {".msi", "application-x-msi"}, {".iso", "media-optical"}, {".sh", "application-x-shellscript"},
        {".html", "text-html"}, {".odt", "x-office-document"}, {".docx", "x-office-document"},
        {".ods", "x-office-spreadsheet"}, {".xlsx", "x-office-spreadsheet"}, {".odp", "x-office-presentation"},
        {".pptx", "x-office-presentation"},
    };
    for (auto &m : map) if (!strcasecmp(x, m.ext)) return m.icon;
    return "text-x-generic";
}

class Icons;
std::unique_ptr<Icons> g_icons;
void rebuild_surface();

class Icons : public Surface {
public:
    explicit Icons(Output *o) : Surface([o] {
        LayerSpec s;
        s.layer = LayerSpec::Bottom;
        s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft;
        s.width = 96;                          // grows with the columns in use
        s.keyboard = LayerSpec::KbOnDemand;
        s.ns = "delayos-desktop-icons";
        s.output = o;
        return s;
    }()) {
        dir_ = desktop_dir();
        watch_ = fswatch::add(dir_, "", [this] { rescan(); }, 150);
        // the Recycle Bin icon shows full/empty (EmptyIcon= of trash.desktop), like Folder View
        trash_watch_ = fswatch::add(trash_files(), "", [this] { rescan(); }, 300);
        // language (Name[ko] of .desktop files), font or scale changed: read the names again (a small folder)
        theme_ = theme::changed.connect([this] { rescan(); });
        load_options();
        rescan();
        if (shown_) show();
    }
    ~Icons() override { fswatch::remove(watch_); fswatch::remove(trash_watch_); theme::changed.disconnect(theme_); }

    // ---- options (CM-52/53, kept in delayosrc [Desktop]; plasmashell's containment config is not used here)
    void load_options() {
        int s = atoi(config::get(kRc, kGroup, "iconSize", "3").c_str());
        isize_ = s <= 1 ? 22 : s == 2 ? 32 : 48;
        sort_ = atoi(config::get(kRc, kGroup, "sortMode", "-1").c_str());
        shown_ = config::get_bool(kRc, kGroup, "showIcons", true);
    }
    int icon_size_option() const { return isize_ == 22 ? 1 : isize_ == 32 ? 2 : 3; }
    int sort_mode() const { return sort_; }
    bool shown() const { return shown_; }
    void set_option(const char *key, const std::string &v) {
        config::set(kRc, kGroup, key, v);
        load_options();
        if (!shown_) { hide(); return; }
        place();
        relabel();
        if (!visible()) show();
        invalidate();
    }
    void refresh() { rescan(); }

    float cell_w() const { return std::max(80.f, isize_ * 1.5f + 16); }   // 88 at 48 px (Folder View pitch)
    float cell_h() const { return isize_ + 59; }                          // 107 at 48 px: icon, gap, two lines
    int rows() const { return std::max(1, int((h_ - 2 * kPad) / cell_h())); }

    // ---- folder contents
    void rescan() {
        std::vector<std::unique_ptr<Entry>> old;
        old.swap(e_);
        DIR *d = opendir(dir_.c_str());
        if (d) {
            while (dirent *de = readdir(d)) {
                if (de->d_name[0] == '.') continue;
                auto e = std::make_unique<Entry>();
                e->file = de->d_name;
                e->path = dir_ + "/" + e->file;
                struct stat st;
                if (stat(e->path.c_str(), &st)) continue;
                e->dir = S_ISDIR(st.st_mode);
                e->size = long(st.st_size);
                e->mtime = st.st_mtime;
                size_t n = e->file.size();
                e->desktop = !e->dir && n > 8 && !e->file.compare(n - 8, 8, ".desktop");
                if (e->desktop) read_desktop(*e);
                else e->label = e->file;
                if (e->icon.empty()) e->icon = mime_icon(*e);
                e_.push_back(std::move(e));
            }
            closedir(d);
        }
        // keep the selection across a rescan
        std::string sel = sel_ >= 0 && sel_ < int(old.size()) ? old[size_t(sel_)]->file : "";
        sel_ = -1;
        for (size_t i = 0; i < e_.size(); i++) if (e_[i]->file == sel) sel_ = int(i);
        hover_ = -1;
        place();
        relabel();
        invalidate();
    }

    // DT-03/04: manual positions (saved per file name) or auto-arranged by the sort mode, columns top to bottom
    void place() {
        int R = h_ > 0 ? rows() : 9;
        std::vector<Entry *> order;
        for (auto &e : e_) order.push_back(e.get());
        auto seed = [](const Entry *e) { return e->file == "this-pc.desktop" ? 0 : e->file == "trash.desktop" ? 1 : 2; };
        std::stable_sort(order.begin(), order.end(), [this, &seed](const Entry *a, const Entry *b) {
            if (seed(a) != seed(b)) return seed(a) < seed(b);
            if (a->dir != b->dir) return a->dir;
            switch (sort_) {
            case 1: return a->size < b->size;
            case 2: return a->mtime < b->mtime;
            case 6: { const char *x = strrchr(a->file.c_str(), '.'), *y = strrchr(b->file.c_str(), '.');
                      int c = strcasecmp(x ? x : "", y ? y : ""); if (c) return c < 0; } [[fallthrough]];
            default: return strcasecmp(a->label.c_str(), b->label.c_str()) < 0;
            }
        });
        std::vector<char> used;
        auto slot = [&used, R](int c, int r) -> char & {
            size_t i = size_t(c) * size_t(R) + size_t(r);
            if (i >= used.size()) used.resize(i + 1, 0);
            return used[i];
        };
        for (auto *e : order) { e->col = e->row = -1; }
        if (sort_ < 0) {
            for (auto *e : order) {
                std::string v = config::get(kPos, "Positions", e->file);
                int c, r;
                if (sscanf(v.c_str(), "%d,%d", &c, &r) == 2 && c >= 0 && r >= 0 && r < R && !slot(c, r)) {
                    e->col = c; e->row = r; slot(c, r) = 1;
                }
            }
        }
        int next = 0;
        for (auto *e : order) {
            if (e->col >= 0) continue;
            while (slot(next / R, next % R)) next++;
            e->col = next / R; e->row = next % R;
            slot(e->col, e->row) = 1;
        }
        int cols = 1;
        for (auto &e : e_) cols = std::max(cols, e->col + 1);
        int want = int(std::ceil(cols * cell_w() + 2 * kPad));
        if (want != spec_.width) set_size(want, 0);
    }

    // two label lines: the longest start that fits, cut after a space when there is one; the rest elided
    void relabel() {
        float s = scale_, maxw = cell_w() - 6;
        for (auto &ep : e_) {
            Entry &e = *ep;
            e.l1.set(e.label, kLabel, Weight::Normal, s);
            e.l2 = TextLayout();
            if (e.l1.width() <= maxw) continue;
            // UTF-8 character starts
            std::vector<size_t> cuts;
            for (size_t i = 1; i < e.label.size(); i++) if ((uint8_t(e.label[i]) & 0xC0) != 0x80) cuts.push_back(i);
            size_t lo = 0, hi = cuts.size();
            TextLayout t;
            while (lo < hi) {   // largest prefix that fits
                size_t mid = (lo + hi + 1) / 2;
                t.set(std::string_view(e.label).substr(0, cuts[mid - 1]), kLabel, Weight::Normal, s);
                if (t.width() <= maxw) lo = mid; else hi = mid - 1;
            }
            size_t cut = lo ? cuts[lo - 1] : (cuts.empty() ? e.label.size() : cuts[0]);
            size_t sp = e.label.rfind(' ', cut);
            // break at the last space that fits, like Folder View ("Install DelayO|S" -> "Install|DelayOS")
            if (sp != std::string::npos && sp > 0) cut = sp + 1;
            std::string_view a = std::string_view(e.label).substr(0, cut), b = std::string_view(e.label).substr(cut);
            while (!a.empty() && a.back() == ' ') a.remove_suffix(1);
            e.l1.set(a, kLabel, Weight::Normal, s);
            e.l2.set(b, kLabel, Weight::Normal, s, maxw);
        }
    }

    Rect cell(const Entry &e) const { return {kPad + e.col * cell_w(), kPad + e.row * cell_h(), cell_w(), cell_h()}; }
    int hit(float x, float y) const {
        for (size_t i = 0; i < e_.size(); i++) {
            Rect r = cell(*e_[i]);
            if (r.inset(2).contains(x, y)) return int(i);
        }
        return -1;
    }
    void inval(int i) { if (i >= 0 && i < int(e_.size())) invalidate(cell(*e_[size_t(i)])); }

    // ---- Surface
    void resized() override { place(); relabel(); }
    void paint(Canvas &c, const Rect &dirty) override {
        c.clear(dirty);
        const auto &t = theme::get();
        int px = int(std::lround(isize_ * c.scale()));
        for (size_t i = 0; i < e_.size(); i++) {
            const Entry &e = *e_[i];
            Rect r = cell(e);
            if (drag_ && int(i) == press_) { r.x = drag_x_ - grab_dx_; r.y = drag_y_ - grab_dy_; }
            if (r.x > dirty.x + dirty.w || r.y > dirty.y + dirty.h || r.x + r.w < dirty.x || r.y + r.h < dirty.y) continue;
            Rect bg = r.inset(2);
            if (int(i) == sel_) c.round(bg, theme::T::rXs, t.accent.with_alpha(drag_ && int(i) == press_ ? .25f : .38f));
            else if (int(i) == hover_) c.round(bg, theme::T::rXs, Color::white(.14f));
            if (pixman_image_t *im = icon::get(e.icon, px)) {
                int iw = pixman_image_get_width(im), ih = pixman_image_get_height(im);
                // image() takes logical coordinates; centre in device pixels, then divide back
                c.image(im, float(c.px(r.x + r.w / 2) - iw / 2) / c.scale(), float(c.px(r.y + 6) + (px - ih) / 2) / c.scale());
            }
            float y = r.y + 6 + isize_ + 6 + e.l1.ascent();
            label(c, e.l1, r, y);
            if (!e.l2.str().empty()) label(c, e.l2, r, y + kLine);
        }
    }
    static void label(Canvas &c, const TextLayout &l, const Rect &r, float base) {
        float x = r.x + (r.w - l.width()) / 2;
        c.text(l, x + 1, base + 1, Color::black(.62f));   // readable on any wallpaper (Plasma's desktop shadow)
        c.text(l, x, base, Color::rgb(0xFFFFFF));
    }

    void pointer_motion(float x, float y) override {
        if (press_ >= 0 && pressing_) {
            if (!drag_ && std::hypot(x - press_x_, y - press_y_) > 5) {
                drag_ = true;
                Rect r = cell(*e_[size_t(press_)]);
                grab_dx_ = press_x_ - r.x; grab_dy_ = press_y_ - r.y;
            }
            if (drag_) {
                invalidate(Rect{drag_x_ - grab_dx_, drag_y_ - grab_dy_, cell_w(), cell_h()});
                drag_x_ = x; drag_y_ = y;
                invalidate(Rect{x - grab_dx_, y - grab_dy_, cell_w(), cell_h()});
                return;
            }
        }
        int h = hit(x, y);
        if (h != hover_) { inval(hover_); hover_ = h; inval(hover_); }
    }
    void pointer_leave() override { if (!pressing_) { inval(hover_); hover_ = -1; } }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        int h = hit(x, y);
        if (b == BTN_RIGHT && pressed) {
            if (h >= 0) { select(h); item_menu(h, x, y); }
            else { select(-1); desktop_menu(output(), x, y); }
            return;
        }
        if (b != BTN_LEFT) return;
        if (pressed) {
            pressing_ = true; press_ = h; press_x_ = drag_x_ = x; press_y_ = drag_y_ = y;
            select(h);
            return;
        }
        pressing_ = false;
        if (drag_) { drop(x, y); drag_ = false; press_ = -1; return; }
        uint64_t now = Loop::now_us();
        if (h >= 0 && h == last_click_ && now - last_click_us_ < 400000) { open(h); last_click_ = -1; }
        else { last_click_ = h; last_click_us_ = now; }
        press_ = -1;
    }
    void key(const KeyEvent &k) override {
        if (!k.pressed) return;
        int R = rows();
        switch (k.sym) {
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: if (sel_ >= 0) open(sel_); return;
        case XKB_KEY_Delete: if (sel_ >= 0) trash(sel_); return;
        case XKB_KEY_Escape: select(-1); return;
        case XKB_KEY_Up: case XKB_KEY_Down: case XKB_KEY_Left: case XKB_KEY_Right: {
            if (e_.empty()) return;
            if (sel_ < 0) { select(0); return; }
            int c = e_[size_t(sel_)]->col, r = e_[size_t(sel_)]->row;
            if (k.sym == XKB_KEY_Up) r--; else if (k.sym == XKB_KEY_Down) r++;
            else if (k.sym == XKB_KEY_Left) c--; else c++;
            for (size_t i = 0; i < e_.size(); i++) if (e_[i]->col == c && e_[i]->row == r && r < R) { select(int(i)); return; }
            return;
        }
        default: break;
        }
        if (k.utf8[0] && uint8_t(k.utf8[0]) >= 0x20 && k.utf8[0] != 0x7f && !k.ctrl && !k.alt && !k.super) type_to_search(k.utf8);
    }

    void select(int i) { if (i == sel_) return; inval(sel_); sel_ = i; inval(sel_); }
    void open(int i) { launch::run({"kioclient", "exec", e_[size_t(i)]->path}); }
    void trash(int i) { launch::run({"kioclient", "move", e_[size_t(i)]->path, "trash:/"}); }

    void drop(float x, float y) {
        Entry &e = *e_[size_t(press_)];
        int c = std::max(0, int((x - grab_dx_ + cell_w() / 2 - kPad) / cell_w()));
        int r = std::clamp(int((y - grab_dy_ + cell_h() / 2 - kPad) / cell_h()), 0, rows() - 1);
        bool taken = false;
        for (auto &o : e_) taken |= o.get() != &e && o->col == c && o->row == r;
        if (!taken) {
            mkdir((settings::config_dir() + "/delayos").c_str(), 0755);   // first save on a fresh (or live) home
            // dragging switches to manual placement (Plasma does the same); every position is kept
            if (sort_ >= 0) { for (auto &o : e_) config::set(kPos, "Positions", o->file, std::to_string(o->col) + "," + std::to_string(o->row));
                              config::set(kRc, kGroup, "sortMode", "-1"); sort_ = -1; }
            config::set(kPos, "Positions", e.file, std::to_string(c) + "," + std::to_string(r));
        }
        place();
        invalidate();
    }

    void item_menu(int i, float x, float y) {
#ifdef DS_HAVE_MENU
        std::string path = e_[size_t(i)]->path;
        std::vector<MenuItem> m;
        m.push_back({_("Open"), "", false, false, true, false, {}, [path] { launch::run({"kioclient", "exec", path}); }});
        m.push_back({_("Move to Trash"), "trash", false, false, true, false, {}, [path] { launch::run({"kioclient", "move", path, "trash:/"}); }});
        menu::popup(output(), x, y, std::move(m));
#else
        (void)i; (void)x; (void)y;
#endif
    }

private:
    std::vector<std::unique_ptr<Entry>> e_;
    std::string dir_;
    int watch_ = -1, theme_ = -1, trash_watch_ = -1;
    int isize_ = 48, sort_ = -1;
    bool shown_ = true;
    int hover_ = -1, sel_ = -1, press_ = -1, last_click_ = -1;
    bool pressing_ = false, drag_ = false;
    float press_x_ = 0, press_y_ = 0, drag_x_ = 0, drag_y_ = 0, grab_dx_ = 0, grab_dy_ = 0;
    uint64_t last_click_us_ = 0;
};

// the icons live on the primary screen; a hotplug that changes it moves them
void rebuild_surface() {
    Output *p = monitor::primary();
    if (g_icons && g_icons->output() == p) return;
    g_icons.reset();
    if (p) g_icons = std::make_unique<Icons>(p);
}
} // namespace

void icons_start() {
    monitor::changed.connect([] { Loop::get().defer(rebuild_surface); });
    rebuild_surface();
}

void deselect() { if (g_icons) g_icons->select(-1); }

void type_to_search(const char *utf8) {
    if (popups::exists("commandbar")) popups::query("commandbar", utf8);
}

void desktop_menu(Output *o, float x, float y) {
#ifdef DS_HAVE_MENU
    Icons *ic = g_icons.get();
    int size = ic ? ic->icon_size_option() : 3, sort = ic ? ic->sort_mode() : -1;
    bool shown = !ic || ic->shown();
    auto opt = [](const char *k, std::string v) { return [k, v] { if (g_icons) g_icons->set_option(k, v); }; };
    auto settings_page = [](const char *p) { return [p] { launch::run({"setsid", "-f", "delay-settings", p}); }; };
    auto helper = [](const char *a) { return [a] { launch::run({"sh", "/usr/lib/delayos/delay-desktop-menu", a}); }; };
    std::vector<MenuItem> view = {
        {_("Large icons"), "", size == 3, true, true, false, {}, opt("iconSize", "3")},
        {_("Medium icons"), "", size == 2, true, true, false, {}, opt("iconSize", "2")},
        {_("Small icons"), "", size == 1, true, true, false, {}, opt("iconSize", "1")},
        {"", "", false, false, true, true, {}, nullptr},
        {_("Auto arrange icons"), "", sort >= 0, true, true, false, {}, opt("sortMode", sort >= 0 ? "-1" : "0")},
        {_("Align icons to grid"), "", true, true, false, false, {}, nullptr},
        {"", "", false, false, true, true, {}, nullptr},
        {_("Show desktop icons"), "", shown, true, true, false, {}, opt("showIcons", shown ? "false" : "true")},
    };
    std::vector<MenuItem> sortby;
    const std::pair<const char *, int> modes[] = {{N_("Name"), 0}, {N_("Size"), 1}, {N_("Item type"), 6}, {N_("Date modified"), 2}};
    for (auto &m : modes) sortby.push_back({_(m.first), "", sort == m.second, true, true, false, {}, opt("sortMode", std::to_string(m.second))});
    std::vector<MenuItem> m = {
        {_("View"), "s:grid", false, false, true, false, view, nullptr},
        {_("Sort by"), "s:sort", false, false, true, false, sortby, nullptr},
        {_("Refresh"), "s:refresh", false, false, shown, false, {}, [] { if (g_icons) g_icons->refresh(); }},
        {"", "", false, false, true, true, {}, nullptr},
        {_("Undo"), "s:undo", false, false, false, false, {}, nullptr},
        {_("Paste"), "s:clipboard", false, false, false, false, {}, nullptr},
        {_("New"), "s:file-plus", false, false, true, false, {
            {_("Folder"), "s:folder", false, false, true, false, {}, helper("new-folder")},
            {_("Text document"), "s:file-text", false, false, true, false, {}, helper("new-text")}}, nullptr},
        {"", "", false, false, true, true, {}, nullptr},
        {_("Display settings"), "s:monitor", false, false, true, false, {}, settings_page("display")},
        {_("Personalization"), "s:brush", false, false, true, false, {}, settings_page("personalisation")},
        {_("Change background"), "s:image", false, false, true, false, {}, settings_page("background")},
        {"", "", false, false, true, true, {}, nullptr},
        {_("Open in Terminal"), "s:terminal", false, false, true, false, {}, helper("terminal")},
    };
    menu::popup(o, x, y, std::move(m), false, 248);   // CM-51: 248 wide
#else
    (void)o; (void)x; (void)y;
#endif
}
}
