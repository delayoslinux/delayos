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
#include "bar/tasks.h"
#include "bus/bus.h"
#include "desktop/desktop.h"
#include "desktop/files.h"
#include "desktop/positions.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "monitor/monitor.h"
#include "search/field.h"
#include "search/ime.h"
#include "settings/fswatch.h"
#include "settings/settings.h"
#include "ui/popup.h"
#include "ui/surface.h"
#include "ui/theme.h"
#include "wl/wl.h"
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
#include <unistd.h>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>
#if __has_include("ui/menu.h")
#include "ui/menu.h"
#define DS_HAVE_MENU 1
#endif

namespace ds::desktop {
namespace {
constexpr const char *kRc = "delayosrc", *kGroup = "Desktop", *kPos = "delayos/desktop-positions";
constexpr float kLabel = 13, kLine = 17, kPad = 16;   // Folder View: 10 pt label (13 px), Qt line height
constexpr float kEditMinW = 204;   // the rename box: "New Text Document.txt" whole at 13 px (G18)
constexpr float kIconTop = 4, kLabelGap = 4;          // icon top in its cell, icon → label (matched to the QML desktop, 1 px)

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
    bool sel = false, base = false;   // selected; selected before the selection box started (Ctrl/Shift + drag)
    TextLayout l1, l2;
    pixman_image_t *thumb = nullptr;   // DT-03 preview (JPEG/PNG), made after the scan
    int thumb_px = 0;
    bool thumb_tried = false;
    ~Entry() { if (thumb) pixman_image_unref(thumb); }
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
// lives as long as the shell, like the backdrops (g_screens): destroyed at exit() it would reach the event loop
// and fswatch after their own static destruction (abort at logout)
std::unique_ptr<Icons> &g_icons = *new std::unique_ptr<Icons>();
void rebuild_surface();

class Icons : public Surface {
public:
    explicit Icons(Output *o) : Surface([o] {
        LayerSpec s;
        s.layer = LayerSpec::Bottom;
        s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft;
        s.width = int(96 + 2 * kPad);                          // grows with the columns in use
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
        // rename (F2): the IME (Hangul …) writes into the name field only while it is open
        ime::attach(this, [this] { return edit_ >= 0 ? &field_ : nullptr; });
        field_.changed = field_.moved = [this] { inval_edit(); ime::update(this); backdrop_ime_update(); };
        // DT-09: files dropped on the icon strip land in the desktop folder at that place
        files::drop_target(this, dir_, [this](float x, float y, const std::vector<std::string> &n) { reserve(n, x, y); });
        if (shown_) show();
    }
    ~Icons() override {
        files::drop_target_remove(this);
        files::drag_forget();
        ime::detach(this);
        if (thumb_job_ >= 0) Loop::get().cancel(thumb_job_);
        fswatch::remove(watch_); fswatch::remove(trash_watch_); theme::changed.disconnect(theme_);
    }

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

    // Keep labels clear of the screen edge. Use the same grid for painting,
    // selecting, renaming, drops and the position file at every output scale.
    float cell_w() const { return std::max(88.f, isize_ * 1.5f + 24); }
    float cell_h() const { return kIconTop + isize_ + kLabelGap + 2 * kLine + 10; }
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
        // previews already made stay (same file, same time, same size): a rescan decodes only new pictures
        for (auto &e : e_)
            for (auto &o : old)
                if (o->file == e->file && o->mtime == e->mtime && o->thumb_tried) {
                    std::swap(e->thumb, o->thumb); e->thumb_px = o->thumb_px; e->thumb_tried = true; break;
                }
        // keep the selection (and an open rename) across a rescan
        std::string sel = sel_ >= 0 && sel_ < int(old.size()) ? old[size_t(sel_)]->file : "";
        sel_ = -1;
        for (size_t i = 0; i < e_.size(); i++) {
            if (e_[i]->file == sel) sel_ = int(i);
            for (auto &o : old) if (o->sel && o->file == e_[i]->file) { e_[i]->sel = true; e_[i]->base = o->base; break; }
        }
        press_ = collapse_ = -1; pressing_ = false;   // indexes of the old list
        if (edit_ >= 0) {
            edit_ = -1;
            for (size_t i = 0; i < e_.size(); i++) if (e_[i]->file == edit_file_) edit_ = int(i);
            if (edit_ < 0) ime::update(this);   // the file went away: the field closes
        }
        hover_ = -1;
        place();
        relabel();
        invalidate();
        queue_thumbs();
        // New > Folder / Text document (G18): the item that appeared goes straight into rename
        if (expect_until_ && Loop::now_us() < expect_until_) {
            for (size_t i = 0; i < e_.size(); i++)
                if (std::find(before_.begin(), before_.end(), e_[i]->file) == before_.end()) {
                    expect_until_ = 0; before_.clear(); select(int(i)); start_rename(int(i)); break;
                }
        } else if (expect_until_) { expect_until_ = 0; before_.clear(); }
    }
    void expect_new() {
        before_.clear();
        for (auto &e : e_) before_.push_back(e->file);
        expect_until_ = Loop::now_us() + 3000000;
    }

    // ---- DT-03 previews: one picture per loop turn, so a folder of photos never stalls input
    static bool is_picture(const std::string &f) {
        const char *x = strrchr(f.c_str(), '.');
        return x && (!strcasecmp(x, ".jpg") || !strcasecmp(x, ".jpeg") || !strcasecmp(x, ".png"));
    }
    void queue_thumbs() {
        if (thumb_job_ >= 0) return;
        int px = int(std::lround(isize_ * scale_));
        for (size_t i = 0; i < e_.size(); i++) {
            Entry &e = *e_[i];
            if (e.dir || !is_picture(e.file) || (e.thumb_tried && e.thumb_px == px)) continue;
            std::string file = e.file;
            thumb_job_ = Loop::get().after(1, [this, file, px] {
                thumb_job_ = -1;
                for (size_t k = 0; k < e_.size(); k++)
                    if (e_[k]->file == file) {
                        Entry &t = *e_[k];
                        if (t.thumb) pixman_image_unref(t.thumb);
                        t.thumb = thumbnail(t.path, px);
                        t.thumb_px = px;
                        t.thumb_tried = true;
                        inval(int(k));
                        break;
                    }
                queue_thumbs();
            });
            return;
        }
    }

    // pasted / dropped files: in manual placement they take the free cells from the click point down
    void reserve(const std::vector<std::string> &names, float x, float y) {
        if (sort_ >= 0 || names.empty()) return;
        int R = rows();
        int c = std::max(0, int((x - kPad) / cell_w())), r = std::clamp(int((y - kPad) / cell_h()), 0, R - 1);
        mkdir((settings::config_dir() + "/delayos").c_str(), 0755);
        DropSlots slots(c, r, R, names, e_.size());
        for (const auto &o : e_) slots.occupy(o->file, o->col, o->row);
        config::Values positions;
        for (const auto &n : names) {
            auto [col, row] = slots.next();
            positions[position_key(n)] = std::to_string(col) + "," + std::to_string(row);
        }
        config::set_many(kPos, "Positions", positions);
        place();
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
        if (sort_ < 0 && !order.empty()) {
            const auto positions = config::get_group(kPos, "Positions");
            // A stale position from a wider monitor must not allocate a huge
            // strip or leave that icon inaccessible after changing displays.
            const auto *output = monitor::primary();
            int limit = output && output->lw > 0 ? std::max(1, int((output->lw - 2 * kPad) / cell_w())) : 256;
            for (auto *e : order) {
                auto it = positions.find(position_key(e->file));
                int c, r;
                if (it != positions.end() && read_cell(it->second, c, r) &&
                    c >= 0 && c < limit && r >= 0 && r < R && !slot(c, r)) {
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
        // an open rename box may be wider than its column (G18): the strip makes room for it meanwhile
        if (edit_ >= 0 && edit_ < int(e_.size())) {
            // the whole box: centred on its cell, or from the left edge for the first column ("New Text Document.txt"
            // was still cut at ".t" with the strip only half a box past the cell centre; global retest G18)
            Rect r = cell(*e_[size_t(edit_)]);
            float bw = std::max(r.w + 24, kEditMinW);
            want = std::max(want, int(std::ceil(std::max(bw + 2, r.x + r.w / 2 + bw / 2 + 1))));
        }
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
            e.l2.set(b, kLabel, Weight::Normal, s);
            if (e.l2.width() > maxw) {
                // elided here, not by the layout: "Document.txt" became "Document...." (its own dot + three; G31).
                // The longest start that fits with "…", without dots or spaces just before it
                std::vector<size_t> bc;
                for (size_t i = 1; i < b.size(); i++) if ((uint8_t(b[i]) & 0xC0) != 0x80) bc.push_back(i);
                size_t l = 0, h = bc.size();
                while (l < h) {
                    size_t mid = (l + h + 1) / 2;
                    t.set(std::string(b.substr(0, bc[mid - 1])) + "…", kLabel, Weight::Normal, s);
                    if (t.width() <= maxw) l = mid; else h = mid - 1;
                }
                std::string_view keep = b.substr(0, l ? bc[l - 1] : 0);
                while (!keep.empty() && (keep.back() == '.' || keep.back() == ' ')) keep.remove_suffix(1);
                e.l2.set(std::string(keep) + "…", kLabel, Weight::Normal, s);
            }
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
    // the box grows and shrinks with the name (Q7): the widest box it can have is repainted
    void inval_edit() {
        if (edit_ < 0 || edit_ >= int(e_.size())) return;
        inval(edit_);
        Rect b = edit_box(*e_[size_t(edit_)]);
        invalidate(Rect{0, b.y - 1, float(spec_.width), b.h + 2});   // its row of the strip
    }

    // ---- Surface
    void resized() override { place(); relabel(); field_.layout(kLabel, scale_); queue_thumbs(); }
    // the rename field: one line where the label was, a little wider than the cell when the strip allows
    Rect edit_box(const Entry &e) const {
        Rect r = cell(e);
        // wide enough for "New Text Document.txt" (the cell width cut it, G18) but only as wide as the name needs
        // (Q7: a short name had a 204 px box running to the screen edge); the strip is at least kEditMinW wide
        float need = 20;
        const std::string &ft = field_.text();
        for (size_t i = 0; i < ft.size(); i++) {
            unsigned char ch = static_cast<unsigned char>(ft[i]);
            if ((ch & 0xC0) == 0x80) continue;
            need += ch >= 0xE1 ? 13.f : ch >= 0x80 ? 9.f : 7.5f;   // Hangul / CJK, other non-ASCII, ASCII at 13 px
        }
        float w = std::min(float(spec_.width) - 2, std::max(r.w + 24, std::min(kEditMinW, need))), x = std::clamp(r.x + (r.w - w) / 2, 1.f, float(spec_.width) - 1 - w);
        return {x, r.y + kIconTop + isize_ + kLabelGap - 3, w, kLine + 6};
    }
    void paint(Canvas &c, const Rect &dirty) override {
        c.clear(dirty);
        const auto &t = theme::get();
        int px = int(std::lround(isize_ * c.scale()));
        for (size_t i = 0; i < e_.size(); i++) {
            const Entry &e = *e_[i];
            Rect r = cell(e);
            // the in-surface drag: every selected icon moves with the pressed one
            bool moving = drag_ && !out_ && press_ >= 0 && (int(i) == press_ || (e.sel && e_[size_t(press_)]->sel));
            if (moving) { r.x += drag_x_ - press_x_; r.y += drag_y_ - press_y_; }
            if (r.x > dirty.x + dirty.w || r.y > dirty.y + dirty.h || r.x + r.w < dirty.x || r.y + r.h < dirty.y) continue;
            Rect bg = r.inset(2);
            if (e.sel) c.round(bg, theme::T::rXs, t.accent.with_alpha(moving ? .25f : .38f));
            else if (int(i) == hover_) c.round(bg, theme::T::rXs, t.dark ? Color::white(.14f) : Color::black(.07f));
            pixman_image_t *im = e.thumb && e.thumb_px == px ? e.thumb : icon::get(e.icon, px);
            if (im) {
                int iw = pixman_image_get_width(im), ih = pixman_image_get_height(im);
                // image() takes logical coordinates; centre in device pixels, then divide back
                c.image(im, float(c.px(r.x + r.w / 2) - iw / 2) / c.scale(), float(c.px(r.y + kIconTop) + (px - ih) / 2) / c.scale());
            }
            if (int(i) == edit_) {
                Rect b = edit_box(e);
                // Q7: a light field in light mode (it was black on the light wallpaper)
                c.round(b, 4, t.dark ? Color::rgb(0x1C1C1F).with_alpha(.96f) : Color::rgb(0xFFFFFF).with_alpha(.97f));
                c.border(b, 4, 1, t.accent);
                field_.paint(c, Rect{b.x + 4, b.y, b.w - 8, b.h}, dirty, t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1A1A1C), t.dark ? Color::white(.5f) : Color::black(.45f), t.accent.with_alpha(.45f), nullptr, true);
                continue;
            }
            float y = r.y + kIconTop + isize_ + kLabelGap + e.l1.ascent();
            label(c, e.l1, r, y, t.dark);
            if (!e.l2.str().empty()) label(c, e.l2, r, y + kLine, t.dark);
        }
    }
    static void label(Canvas &c, const TextLayout &l, const Rect &r, float base, bool dark) {
        float x = r.x + (r.w - l.width()) / 2;
        // readable on any wallpaper (Plasma's desktop shadow). Light mode has a light wallpaper: dark text with a light
        // shadow (white text was nearly unreadable there, final ISO test 16)
        c.text(l, x + 1, base + 1, dark ? Color::black(.62f) : Color::white(.70f));
        c.text(l, x, base, dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1B1B1F));
    }

    void pointer_motion(float x, float y) override {
        if (band_press_) { empty_motion(x, y); return; }
        if (press_ >= 0 && pressing_) {
            if (!drag_ && std::hypot(x - press_x_, y - press_y_) > 5) {
                drag_ = true;
                collapse_ = -1;
                Rect r = cell(*e_[size_t(press_)]);
                grab_dx_ = press_x_ - r.x; grab_dy_ = press_y_ - r.y;
                out_ = start_out_drag(r);
                if (out_) { invalidate(); return; }
            }
            if (drag_ && !out_) {
                bool many = sel_count() > 1;
                invalidate(Rect{drag_x_ - grab_dx_, drag_y_ - grab_dy_, cell_w(), cell_h()});
                drag_x_ = x; drag_y_ = y;
                invalidate(Rect{x - grab_dx_, y - grab_dy_, cell_w(), cell_h()});
                if (many) invalidate();   // the fallback drag of a group (no data device): the strip is small
                return;
            }
        }
        int h = hit(x, y);
        if (h != hover_) { inval(hover_); hover_ = h; inval(hover_); }
    }
    // DT-09 out: the icon leaves as a real drag (text/uri-list), so Dolphin, apps and the dock take it; dropped back
    // on this desktop it only gets a new place (drop()), as the in-surface drag did before
    bool start_out_drag(const Rect &r) {
        const Entry &e = *e_[size_t(press_)];
        int bs = std::max(1, int(std::ceil(scale_ - 0.01f)));
        pixman_image_t *im = e.thumb ? e.thumb : icon::get(e.icon, isize_ * bs);
        float ix = r.x + (r.w - isize_) / 2, iy = r.y + kIconTop;
        int hx = int(std::lround(press_x_ - ix)), hy = int(std::lround(press_y_ - iy));
        // a selected icon takes the whole selection with it (the pressed one first)
        std::vector<std::string> paths = {e.path};
        if (e.sel) for (auto &o : e_) if (o->sel && o.get() != &e) paths.push_back(o->path);
        return files::start_drag(this, press_serial_, paths, im, isize_, bs, hx, hy,
            [this, f = e.file](Surface *s, float x, float y) {
                if (s->output() != output()) return;
                // the list may have been scanned again meanwhile: find the icon by name
                for (size_t i = 0; i < e_.size(); i++) if (e_[i]->file == f) { press_ = int(i); drop(x, y); return; }
            },
            [this] {
                drag_ = out_ = pressing_ = false;
                press_ = -1;
                invalidate();
            });
    }
    void pointer_leave() override { if (!pressing_) { inval(hover_); hover_ = -1; } }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        int h = hit(x, y);
        // a click anywhere but the open name field ends the rename, like Folder View (focus out = accept)
        if (pressed && edit_ >= 0 && !edit_box(*e_[size_t(edit_)]).contains(x, y)) end_rename(true);
        if (b == BTN_RIGHT && pressed) {
            // on a selected icon the menu is for the whole selection; on another icon that one becomes the selection
            if (h >= 0) { if (is_sel(h)) sel_ = h; else select(h); item_menu(h, x, y); }
            else { select(-1); desktop_menu(output(), x, y); }
            return;
        }
        if (b != BTN_LEFT || (edit_ >= 0 && h == edit_)) return;
        if (pressed) {
            collapse_ = -1;
            if (h < 0) { press_ = -1; pressing_ = false; empty_press(x, y); return; }   // click / selection box
            press_x_ = drag_x_ = x; press_y_ = drag_y_ = y;
            press_serial_ = Wl::get().last_serial;   // the button press: a drag out must name it
            if (mod(XKB_MOD_NAME_CTRL)) {            // Ctrl+click: add / take out
                set_sel(h, !is_sel(h));
                sel_ = is_sel(h) ? h : -1;
                if (sel_ < 0) { press_ = -1; pressing_ = false; return; }
            } else if (mod(XKB_MOD_NAME_SHIFT) && sel_ >= 0 && sel_ < int(e_.size())) {
                select_range(sel_, h);               // Shift+click: from the last clicked icon to this one
            } else if (is_sel(h)) {
                // a group is selected: the press may start dragging it; a plain click picks this one (at release)
                sel_ = h;
                if (sel_count() > 1) collapse_ = h;
            } else select(h);
            pressing_ = true; press_ = h;
            return;
        }
        if (band_press_) { empty_release(); return; }
        pressing_ = false;
        if (drag_) { if (press_ >= 0) drop(x, y); drag_ = false; press_ = -1; invalidate(); return; }
        if (collapse_ >= 0 && collapse_ == h) select(h);
        collapse_ = -1;
        uint64_t now = Loop::now_us();
        if (h >= 0 && h == last_click_ && now - last_click_us_ < 400000) { open(h); last_click_ = -1; }
        else { last_click_ = h; last_click_us_ = now; }
        press_ = -1;
    }
    void keyboard_enter() override { keyboard_back(); }
    void keyboard_leave() override { if (edit_ >= 0) end_rename(true); }
    // keys that reach the wallpaper while a rename is open (started from its New menu, G18) end up here too
    bool rename_key(const KeyEvent &k) { if (edit_ < 0) return false; key(k); return true; }
    TextField *edit_field() { return edit_ >= 0 ? &field_ : nullptr; }
    void finish_rename() { if (edit_ >= 0) end_rename(true); }
    void key(const KeyEvent &k) override {
        if (!k.pressed) return;
        if (edit_ >= 0) {   // the name field has the keys (the IME writes Hangul into it directly)
            if (k.sym == XKB_KEY_Return || k.sym == XKB_KEY_KP_Enter) end_rename(true);
            else if (k.sym == XKB_KEY_Escape) end_rename(false);
            else field_.key(k);
            return;
        }
        int R = rows();
        if (k.ctrl && !k.alt && !k.super) {   // Folder View shortcuts
            switch (xkb_keysym_to_lower(k.sym)) {
            case XKB_KEY_a: for (size_t i = 0; i < e_.size(); i++) set_sel(int(i), true); return;
            case XKB_KEY_c: if (auto p = sel_paths(false); !p.empty()) files::copy(p, false); return;
            case XKB_KEY_x: if (auto p = sel_paths(true); !p.empty()) files::copy(p, true); return;
            case XKB_KEY_v: paste_at(-1, -1); return;
            case XKB_KEY_z: files::undo(); return;
            default: return;
            }
        }
        switch (k.sym) {
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: open_selected(); return;
        case XKB_KEY_Delete: trash_paths(sel_paths(true)); return;
        case XKB_KEY_F2: if (is_sel(sel_)) start_rename(sel_); return;
        case XKB_KEY_Escape: select(-1); return;
        case XKB_KEY_Up: case XKB_KEY_Down: case XKB_KEY_Left: case XKB_KEY_Right: {
            if (e_.empty()) return;
            if (sel_ < 0 || sel_ >= int(e_.size())) { select(0); return; }
            int c = e_[size_t(sel_)]->col, r = e_[size_t(sel_)]->row;
            if (k.sym == XKB_KEY_Up) r--; else if (k.sym == XKB_KEY_Down) r++;
            else if (k.sym == XKB_KEY_Left) c--; else c++;
            for (size_t i = 0; i < e_.size(); i++) if (e_[i]->col == c && e_[i]->row == r && r < R) { select(int(i)); return; }
            return;
        }
        default: break;
        }
        if (k.utf8[0] && uint8_t(k.utf8[0]) >= 0x20 && k.utf8[0] != 0x7f && !k.alt && !k.super) type_to_search(k.utf8);
    }

    // ---- selection: Entry::sel marks every selected icon; sel_ is the one clicked last (keys, Shift+click, F2)
    static bool mod(const char *name) {
        xkb_state *x = Wl::get().xkb;
        return x && xkb_state_mod_name_is_active(x, name, XKB_STATE_MODS_EFFECTIVE) > 0;
    }
    bool is_sel(int i) const { return i >= 0 && i < int(e_.size()) && e_[size_t(i)]->sel; }
    int sel_count() const { int n = 0; for (auto &e : e_) n += e->sel; return n; }
    void set_sel(int i, bool on) {
        if (i < 0 || i >= int(e_.size()) || e_[size_t(i)]->sel == on) return;
        e_[size_t(i)]->sel = on;
        inval(i);
    }
    void select(int i) {   // only this one (-1: none)
        for (size_t k = 0; k < e_.size(); k++) set_sel(int(k), int(k) == i);
        sel_ = i;
    }
    void select_range(int a, int b) {   // in reading order of the grid (columns top to bottom)
        auto key = [this](int i) { return e_[size_t(i)]->col * 4096 + e_[size_t(i)]->row; };
        int lo = std::min(key(a), key(b)), hi = std::max(key(a), key(b));
        for (size_t k = 0; k < e_.size(); k++) set_sel(int(k), key(int(k)) >= lo && key(int(k)) <= hi);
    }
    // the selected files; movable: without the desktop's own links (they are never cut or trashed)
    std::vector<std::string> sel_paths(bool movable) const {
        std::vector<std::string> p;
        for (auto &e : e_) if (e->sel && !(movable && e->desktop)) p.push_back(e->path);
        return p;
    }
    void open_selected() {
        std::vector<int> v;
        for (size_t i = 0; i < e_.size(); i++) if (e_[i]->sel) v.push_back(int(i));
        if (v.size() > 16) v.resize(16);   // a slip of the Enter key must not start a hundred programs
        for (int i : v) open(i);
    }
    void trash_paths(const std::vector<std::string> &paths) {
        if (paths.empty()) return;
        std::vector<std::string> cmd = {"kioclient", "move"};   // one KIO job for all of them
        cmd.insert(cmd.end(), paths.begin(), paths.end());
        cmd.push_back("trash:/");
        launch::run(cmd);
        for (auto &p : paths) files::did_trash(p);
    }

    // ---- the selection box (the left button dragged from an empty place; also from the wallpaper beside the strip)
    void empty_press(float x, float y) {
        if (edit_ >= 0) end_rename(true);
        bool add = mod(XKB_MOD_NAME_CTRL) || mod(XKB_MOD_NAME_SHIFT);
        if (!add) select(-1);
        for (auto &e : e_) e->base = e->sel;
        band_press_ = true; band_ = false;
        band_x_ = x; band_y_ = y;
        last_click_ = -1;
        int h = hover_; hover_ = -1; inval(h);
    }
    void empty_motion(float x, float y) {
        if (!band_press_) return;
        if (!band_ && std::hypot(x - band_x_, y - band_y_) < 4) return;
        band_ = true;
        Rect b{std::min(x, band_x_), std::min(y, band_y_), std::fabs(x - band_x_), std::fabs(y - band_y_)};
        band::show(output(), b);
        for (size_t i = 0; i < e_.size(); i++) {
            // the icon and its label, not the whole cell: the box has to reach the icon like in Windows
            Rect r = cell(*e_[i]).inset(8);
            bool in = r.x < b.x + b.w && r.x + r.w > b.x && r.y < b.y + b.h && r.y + r.h > b.y;
            set_sel(int(i), e_[i]->base || in);
            if (in) sel_ = int(i);
        }
    }
    void empty_release() {
        if (!band_press_) return;
        band_press_ = band_ = false;
        band::hide();
        if (!is_sel(sel_)) { sel_ = -1; for (size_t i = 0; i < e_.size(); i++) if (e_[i]->sel) { sel_ = int(i); break; } }
    }

    void open(int i) {
        const Entry &e = *e_[size_t(i)];
        // the Recycle Bin link (URL=trash:/): kioclient handed Files a kio-fuse folder (/run/user/…/kio-fuse-…/trash,
        // final ISO test G4) instead of its Trash view; Files opens trash: itself
        if (e.desktop && e.file == "trash.desktop") launch::run({"delay-files", "trash:/"});
        else if (!e.desktop && !e.dir && access("/usr/lib/delayos/delay-open-with-native", X_OK) == 0)
            launch::run({"/usr/lib/delayos/delay-open-with-native", "--auto", e.path});
        else launch::run({"kioclient", "exec", e.path});
        // no highlight left on the icon once its window has opened (G31): the pointer is in that window now
        int h = hover_; hover_ = -1; inval(h);
        select(-1);
    }
    // the desktop's own links (내 PC, 휴지통, DelayOS 설치) are .desktop files: they are never cut, renamed or trashed here
    bool special(int i) const { return e_[size_t(i)]->desktop; }
    void trash(int i) { if (!special(i)) trash_paths({e_[size_t(i)]->path}); }
    void paste_at(float x, float y) {
        if (!files::can_paste()) return;
        files::paste(dir_, [this, x, y](const std::vector<std::string> &n) {
            if (x >= 0) reserve(n, x, y);
        });
    }

    // ---- rename (F2 / menu): an inline one-line field in place of the label
    void start_rename(int i) {
        if (special(i)) return;
        if (edit_ >= 0) end_rename(true);
        edit_ = i;
        edit_file_ = e_[size_t(i)]->file;
        field_.focused = true;
        field_.set_text(edit_file_);
        // the name is selected without its extension (typing replaces "New Text Document", keeps ".txt"; G18)
        size_t dot = edit_file_.rfind('.');
        field_.select_range(0, e_[size_t(i)]->dir || dot == std::string::npos || dot == 0 ? edit_file_.size() : dot);
        field_.layout(kLabel, scale_);
        inval_edit();
        ime::update(this);
        backdrop_ime_update();
        place();          // room for the wider box
        inval_edit();
    }
    void end_rename(bool accept) {
        if (edit_ < 0) return;
        inval_edit();
        std::string from = dir_ + "/" + edit_file_, name = field_.text();
        while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
        while (!name.empty() && (name[0] == ' ' || name[0] == '\t')) name.erase(0, 1);
        edit_ = -1;
        field_.clear();
        ime::update(this);
        backdrop_ime_update();
        place();
        invalidate();
        if (!accept || name.empty() || name == edit_file_ || name == "." || name == ".." || name.find('/') != std::string::npos) return;
        std::string to = dir_ + "/" + name;
        struct stat st;
        if (lstat(to.c_str(), &st) == 0) return;           // never over another file
        if (rename(from.c_str(), to.c_str())) return;
        files::did_rename(from, to);
        // the icon keeps its place under the new name
        std::string pos = config::get(kPos, "Positions", position_key(edit_file_));
        if (!pos.empty()) config::set(kPos, "Positions", position_key(name), pos);
    }


    void drop(float x, float y) {
        Entry &e = *e_[size_t(press_)];
        int c = std::max(0, int((x - grab_dx_ + cell_w() / 2 - kPad) / cell_w()));
        int r = std::clamp(int((y - grab_dy_ + cell_h() / 2 - kPad) / cell_h()), 0, rows() - 1);
        // a selected icon moves the whole selection by the same number of cells; the group stays on the grid, and
        // it moves only when every target cell is free (nothing is pushed away or stacked)
        std::vector<Entry *> mv = {&e};
        if (e.sel) for (auto &o : e_) if (o->sel && o.get() != &e) mv.push_back(o.get());
        int dc = c - e.col, dr = r - e.row;
        if (mv.size() > 1) {
            int minc = e.col, minr = e.row, maxr = e.row;
            for (auto *m : mv) { minc = std::min(minc, m->col); minr = std::min(minr, m->row); maxr = std::max(maxr, m->row); }
            dc = std::max(dc, -minc);
            dr = std::clamp(dr, -minr, std::max(-minr, rows() - 1 - maxr));
        }
        bool taken = false;
        for (auto &o : e_) {
            if (std::find(mv.begin(), mv.end(), o.get()) != mv.end()) continue;
            for (auto *m : mv) taken |= o->col == m->col + dc && o->row == m->row + dr;
        }
        if (!taken) {
            mkdir((settings::config_dir() + "/delayos").c_str(), 0755);   // first save on a fresh (or live) home
            // dragging switches to manual placement (Plasma does the same); every position is kept
            config::Values positions;
            if (sort_ >= 0) {
                for (auto &o : e_)
                    positions[position_key(o->file)] = std::to_string(o->col) + "," + std::to_string(o->row);
            }
            for (auto *m : mv)
                positions[position_key(m->file)] = std::to_string(m->col + dc) + "," + std::to_string(m->row + dr);
            if (config::set_many(kPos, "Positions", positions) && sort_ >= 0 &&
                config::set(kRc, kGroup, "sortMode", "-1")) sort_ = -1;
        }
        place();
        invalidate();
    }

    // DT-06: the icon menu (Folder View's: open, cut/copy/paste, rename, trash, properties)
    void item_menu(int i, float x, float y) {
#ifdef DS_HAVE_MENU
        if (is_sel(i) && sel_count() > 1) {   // several icons: what can be done with all of them
            std::vector<std::string> all = sel_paths(false), mov = sel_paths(true);
            std::vector<MenuItem> m;
            m.push_back({_("Open"), "u:external", false, false, true, false, {}, [this] { open_selected(); }});
            m.push_back({"", "", false, false, true, true, {}, nullptr});
            m.push_back({_("Cut"), "u:scissors", false, false, !mov.empty(), false, {}, [mov] { files::copy(mov, true); }});
            m.push_back({_("Copy"), "u:copy", false, false, true, false, {}, [all] { files::copy(all, false); }});
            m.push_back({"", "", false, false, true, true, {}, nullptr});
            m.push_back({_("Move to Trash"), "u:trash", false, false, !mov.empty(), false, {}, [this, mov] { trash_paths(mov); }});
            menu::popup(output(), x, y, std::move(m));
            return;
        }
        const Entry &e = *e_[size_t(i)];
        std::string path = e.path, file = e.file;
        bool sp = e.desktop, trash_link = file == "trash.desktop", dir = e.dir;
        auto idx = [this, file] { for (size_t k = 0; k < e_.size(); k++) if (e_[k]->file == file) return int(k); return -1; };
        std::vector<MenuItem> m;
        m.push_back({_("Open"), "u:external", false, false, true, false, {}, [this, idx] { int k = idx(); if (k >= 0) open(k); }});
        if (!sp && !dir && access("/usr/lib/delayos/delay-open-with-native", X_OK) == 0)
            m.push_back({_("Open with…"), "u:folder-open", false, false, true, false, {}, [path] {
                launch::run({"/usr/lib/delayos/delay-open-with-native", path});
            }});
        if (trash_link)
            m.push_back({_("Empty Trash"), "u:trash", false, false, !trash_empty(), false, {}, [this, x, y] {
                // a second, explicit choice before anything is deleted for good (ktrash6 itself never asks)
                std::vector<MenuItem> ok = {
                    {_("Delete All Items Permanently"), "u:trash", false, false, true, false, {}, [] { launch::run({"ktrash6", "--empty"}); }},
                    {_("Cancel"), "u:x", false, false, true, false, {}, nullptr},
                };
                menu::popup(output(), x, y, std::move(ok), false, 288);   // wide enough for the whole label (G31)
            }});
        m.push_back({"", "", false, false, true, true, {}, nullptr});
        m.push_back({_("Cut"), "u:scissors", false, false, !sp, false, {}, [path] { files::copy({path}, true); }});
        m.push_back({_("Copy"), "u:copy", false, false, true, false, {}, [path] { files::copy({path}, false); }});
        if (dir)
            m.push_back({_("Paste Into Folder"), "u:clipboard", false, false, files::can_paste(), false, {}, [path] { files::paste(path); }});
        m.push_back({"", "", false, false, true, true, {}, nullptr});
        m.push_back({_("Rename"), "u:rename", false, false, !sp, false, {}, [this, idx] { int k = idx(); if (k >= 0) start_rename(k); }});
        m.push_back({_("Move to Trash"), "u:trash", false, false, !sp, false, {}, [this, idx] { int k = idx(); if (k >= 0) trash(k); }});
        m.push_back({"", "", false, false, true, true, {}, nullptr});
        m.push_back({_("Properties"), "u:info", false, false, true, false, {}, [path] { properties(path); }});
        menu::popup(output(), x, y, std::move(m));
#else
        (void)i; (void)x; (void)y;
#endif
    }
    // the Files app's own Properties dialog (delayos-apps-native 0.1.0-6); through the FileManager1 D-Bus interface it
    // was Dolphin's, titled "… — Dolphin" (G18). Without the native Files: that interface, as before
    static void properties(const std::string &path) {
        if (access("/usr/lib/delayos/delay-files-native", X_OK) == 0) { launch::run({"/usr/lib/delayos/delay-files-native", "--properties", path}); return; }
        std::string uri = files::uri_of(path);
        sd_bus_call_method_async(bus::session(), nullptr, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                 "org.freedesktop.FileManager1", "ShowItemProperties", nullptr, nullptr, "ass", 1, uri.c_str(), "");
    }

private:
    std::vector<std::unique_ptr<Entry>> e_;
    std::string dir_;
    int watch_ = -1, theme_ = -1, trash_watch_ = -1;
    int isize_ = 48, sort_ = -1;
    bool shown_ = true;
    int hover_ = -1, sel_ = -1, press_ = -1, last_click_ = -1;
    int collapse_ = -1;                           // a click on one icon of a group: it alone stays selected at release
    bool band_press_ = false, band_ = false;      // the left button is down on an empty place; the box is showing
    float band_x_ = 0, band_y_ = 0;               // where it went down
    bool pressing_ = false, drag_ = false, out_ = false;   // out_: the drag is a real (Wayland) drag now
    uint32_t press_serial_ = 0;
    float press_x_ = 0, press_y_ = 0, drag_x_ = 0, drag_y_ = 0, grab_dx_ = 0, grab_dy_ = 0;
    uint64_t last_click_us_ = 0;
    int edit_ = -1, thumb_job_ = -1;   // entry being renamed; pending preview decode
    std::string edit_file_;
    TextField field_;
    std::vector<std::string> before_;   // the names before New > …, see expect_new
    uint64_t expect_until_ = 0;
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
    files::init();
    monitor::changed.connect([] { Loop::get().defer(rebuild_surface); });
    rebuild_surface();
}

void deselect() { if (g_icons) { g_icons->finish_rename(); g_icons->select(-1); } }
// keys on the wallpaper: an open rename first; else the icon keys (Ctrl+A/C/X/V/Z, Delete, Enter, F2, arrows) work
// there too: a selection box drawn from the wallpaper leaves the keyboard on the wallpaper, not on the icon strip
bool icons_key(const KeyEvent &e) {
    if (!g_icons) return false;
    if (g_icons->rename_key(e)) return true;
    if (!g_icons->shown()) return false;
    g_icons->key(e);
    return true;
}
void empty_press(Output *o, float x, float y) {
    if (g_icons && g_icons->shown() && g_icons->output() == o) g_icons->empty_press(x, y);
    else deselect();
}
void empty_motion(float x, float y) { if (g_icons) g_icons->empty_motion(x, y); }
void empty_release() { if (g_icons) g_icons->empty_release(); }
TextField *icons_edit_field() { return g_icons ? g_icons->edit_field() : nullptr; }

// DT-09 on the wallpaper of any screen: the files go into the desktop folder (placed by the icon strip)
void backdrop_drop(Surface *s, bool on) {
    // the icon strip is anchored at the output's top-left, so a drop on the backdrop beside it lands in the same
    // coordinates: the new icons go where they were dropped (on the strip's output; others keep the auto place)
    if (on) files::drop_target(s, desktop_dir(), [s](float x, float y, const std::vector<std::string> &n) {
        if (g_icons && g_icons->output() == s->output()) g_icons->reserve(n, x, y);
    });
    else files::drop_target_remove(s);
}

// DT-08 / CB-43: keys typed on the empty desktop open the command bar with them. The desktop has no IME
// attached, so with fcitx5's Hangul engine on the keys arrive as Latin letters: they go with the U+001E
// prefix and the command bar composes the Hangul itself (CB-16). The engine is asked once per burst.
namespace {
std::string g_typed;          // keys of this burst not yet handed over
int g_burst_timer = -1;
enum { ImUnknown, ImAsking, ImHangul, ImOther } g_im = ImUnknown;

bool has_latin(const std::string &s) {
    for (unsigned char c : s) if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return true;
    return false;
}
void hand_over() {
    if (g_typed.empty() || !popups::exists("commandbar")) return;
    std::string t = g_im == ImHangul && has_latin(g_typed) ? "\x1e" + g_typed : g_typed;
    popups::query("commandbar", t);
}
int im_reply(sd_bus_message *m, void *, sd_bus_error *) {
    const char *im = nullptr;
    g_im = !sd_bus_message_is_method_error(m, nullptr) && sd_bus_message_read(m, "s", &im) >= 0 && im && !strcmp(im, "hangul")
         ? ImHangul : ImOther;
    hand_over();
    return 0;
}
}

void type_to_search(const char *utf8) {
    if (!popups::exists("commandbar")) return;
    g_typed += utf8;
    // CB-42: keys < 0.7 s apart are one growing text; after a pause the next key starts a new one
    if (g_burst_timer >= 0) Loop::get().cancel(g_burst_timer);
    g_burst_timer = Loop::get().after(700, [] { g_burst_timer = -1; g_typed.clear(); g_im = ImUnknown; });
    if (g_im == ImAsking) return;                       // sent together when the answer comes
    if (g_im != ImUnknown || !has_latin(g_typed)) { hand_over(); return; }
    g_im = ImAsking;
    sd_bus_message *call = nullptr;
    if (sd_bus_message_new_method_call(bus::session(), &call, "org.fcitx.Fcitx5", "/controller",
                                       "org.fcitx.Fcitx.Controller1", "CurrentInputMethod") < 0 ||
        sd_bus_call_async(bus::session(), nullptr, call, im_reply, nullptr, 150000) < 0) {
        g_im = ImOther;                                  // no fcitx5: plain text
        hand_over();
    }
    sd_bus_message_unref(call);
}
void desktop_menu(Output *o, float x, float y) {
#ifdef DS_HAVE_MENU
    Icons *ic = g_icons.get();
    int size = ic ? ic->icon_size_option() : 3, sort = ic ? ic->sort_mode() : -1;
    bool shown = !ic || ic->shown();
    auto opt = [](const char *k, std::string v) { return [k, v] { if (g_icons) g_icons->set_option(k, v); }; };
    auto settings_page = [](const char *p) { return [p] { launch::run({"setsid", "-f", "delay-settings", p}); }; };
    auto helper = [](const char *a) { return [a] { launch::run({"sh", "/usr/lib/delayos/delay-desktop-menu", a}); }; };
    auto make_new = [](const char *a) { return [a] { if (g_icons) g_icons->expect_new(); launch::run({"sh", "/usr/lib/delayos/delay-desktop-menu", a}); }; };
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
        {_("Undo"), "s:undo", false, false, files::can_undo(), false, {}, [] { files::undo(); }},
        {_("Paste"), "s:clipboard", false, false, files::can_paste() && shown, false, {}, [x, y] { if (g_icons) g_icons->paste_at(x, y); }},
        {_("New"), "s:file-plus", false, false, true, false, {
            {_("Folder"), "s:folder", false, false, true, false, {}, make_new("new-folder")},
            {_("Text document"), "s:file-text", false, false, true, false, {}, make_new("new-text")}}, nullptr},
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

namespace ds::desktop {
void keyboard_back() {
    uint64_t now = Loop::now_us(), gone = tasks::last_unmap();
    if (!gone || now - gone > 600000) return;   // a click on the desktop, typing to search: keep it
    if (tasks::Window *w = tasks::recent()) tasks::activate(w);
}
}
