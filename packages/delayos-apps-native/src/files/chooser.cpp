// Native, on-demand application picker shared by Files and the desktop.
// The file path is always an argument, never a command string.
#include "../common/syskit.h"
#include "core/apps.h"
#include "core/mime.h"
#include "core/util.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
using sk::tr;
namespace file = dsf::core;

namespace {
bool regular(const std::string &p) {
    struct stat st {};
    return !p.empty() && p[0] == '/' && stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}
struct Picker {
    std::string path, mime, custom;
    std::vector<file::apps::Handler> choices;
    std::vector<std::pair<std::string, std::string>> folded;
    std::vector<size_t> visible, matches;
    Window *win;
    ListView *list;
    TextField *search;
    CheckBox *remember;
    Button *open;
    Label *empty;

    void index_choices() {
        folded.clear();
        folded.reserve(choices.size());
        for (const auto &h : choices)
            folded.emplace_back(file::lower_ascii(h.app.name), file::lower_ascii(h.app.id));
    }
    void filter(const std::string &text, bool force = false) {
        matches.clear();
        const auto q = file::lower_ascii(file::strip(text));
        for (size_t i = 0; i < folded.size(); ++i) {
            const auto &[name, id] = folded[i];
            if (q.empty() || name.find(q) != std::string::npos || id.find(q) != std::string::npos)
                matches.push_back(i);
        }
        if (!force && matches == visible && (visible.empty() || list->current() == 0)) {
            if (!visible.empty()) list->reveal_row(0);
            return;
        }
        visible.swap(matches);
        list->reset();
        list->set_current(visible.empty() ? -1 : 0);
        if (!visible.empty()) list->reveal_row(0);
        list->set_visible(!visible.empty());
        empty->set_visible(visible.empty());
        sync();
    }
    const file::apps::App *current() const {
        const int i = list->current();
        return i >= 0 && size_t(i) < visible.size() ? &choices[visible[i]].app : nullptr;
    }
    void sync() {
        const auto *a = current();
        open->set_enabled(a != nullptr);
        const bool can = a && !a->id.empty() && !mime.empty();
        if (!can) remember->set_checked(false);
        remember->set_enabled(can);
    }
    void accept() {
        const auto *a = current();
        if (!a || !regular(path)) { win->toast(tr("앱을 열지 못했어요"), "info"); return; }
        std::string error;
        if (a->id.empty()) {
            if (!regular(custom) || !file::spawn_detached({custom, path})) {
                win->toast(tr("앱을 열지 못했어요"), "info"); return;
            }
        } else {
            if (!file::apps::launch_with(a->id, {path}, error)) { win->toast(error, "info"); return; }
            if (remember->checked()) {
                const std::string desktop = a->id + ".desktop";
                if (file::run({"xdg-mime", "default", desktop, mime}, 4).rc != 0 ||
                    file::strip(file::run({"xdg-mime", "query", "default", mime}, 4).out) != desktop) {
                    remember->set_checked(false);
                    win->toast(tr("적용하지 못했습니다"), "info"); return;
                }
            }
        }
        win->close();
    }
    void browse() {
        portal::ChooserOptions opts;
        opts.title = tr("다른 앱 선택…"); opts.current_folder = "/usr/bin";
        portal::choose_file(opts, [this](std::vector<std::string> uris) {
            if (uris.empty()) return;
            auto p = portal::uri_to_path(uris.front());
            if (!regular(p) || access(p.c_str(), X_OK)) {
                win->toast(tr("앱을 열지 못했어요"), "info"); return;
            }
            if (!custom.empty()) choices.erase(choices.begin());
            custom = p;
            choices.insert(choices.begin(), file::apps::Handler{{"", p, "application-x-executable"}, false});
            index_choices(); search->set_text(""); filter("", true); list->focus();
        });
    }
    void build() {
        int width = 520, height = 574;
        for (auto *o : Wl::get().outputs) if (o->lw > 0 && o->lh > 0) {
            width = std::min(width, o->lw - 40);
            height = std::min(height, o->lh - 100);
        }
        win = new Window(tr("앱 선택"), "org.delayos.Files", width, height);
        win->set_min_size(std::min(380, width), std::min(320, height));
        auto *col = column(10); col->padding(16, 20);
        col->add<Label>(file::basename(path), 16, Weight::SemiBold);
        auto *line = row(8); col->adopt(line);
        search = line->add<TextField>(tr("앱 검색")); search->stretch = 1;
        search->glyph = "search"; search->clearable = true;
        line->add<Button>(tr("찾아보기"))->clicked = [this] { browse(); };
        list = col->add<ListView>(); list->stretch = 1; list->row_h = 46; list->gap = 2;
        list->count = [this] { return int(visible.size()); };
        const auto recommended = tr("추천");
        list->paint_row = [this, recommended](Canvas &c, int i, const Rect &r, const ListView::RowState &state) {
            const auto &choice = choices.at(visible.at(i));
            const auto &a = choice.app;
            const auto &t = theme::get();
            draw_row_bg(c, r, state, 10);
            draw_icon(c, a.icon.empty() ? "application-x-executable" : a.icon, {r.x + 11, r.y + 9, 28, 28});
            float right = r.x + r.w - 18;
            if (choice.recommended && r.w >= 320) {
                TextLayout badge;
                badge.set(recommended, 11, Weight::Medium, c.scale(), r.w * .35f);
                right -= badge.width();
                c.text(badge, right, r.y + (r.h - badge.height()) / 2 + badge.ascent(), t.text2());
                right -= 12;
            }
            TextLayout text; text.set(a.name, 13, Weight::Medium, c.scale(), right - r.x - 52);
            c.text(text, r.x + 52, r.y + (r.h - text.height()) / 2 + text.ascent(), t.text1());
        };
        empty = col->add<Label>(tr("검색 결과가 없습니다")); empty->stretch = 1;
        empty->text_align = Align::Center; empty->tone = Tone::Secondary;
        remember = col->add<CheckBox>(tr("이 형식의 기본 앱으로 설정"));
        auto *buttons = row(8); col->adopt(buttons); buttons->add<Spacer>();
        buttons->add<Button>(tr("취소"))->clicked = [this] { win->close(); };
        open = buttons->add<Button>(tr("열기")); open->variant = Button::Accent;
        open->clicked = [this] { accept(); };
        list->selection_changed = [this] { sync(); };
        list->activated = [this](int) { accept(); };
        search->changed = [this](const std::string &text) { filter(text); };
        search->submitted = [this] { if (current()) accept(); };
        win->on_key = [this](const KeyEvent &e) {
            if (!e.pressed) return false;
            if (e.sym == XKB_KEY_Escape) { win->close(); return true; }
            if (e.sym == XKB_KEY_Down && search->has_focus() && current()) { list->focus(); return true; }
            return false;
        };
        win->set_root(col); index_choices(); filter("", true); win->set_focus(search); win->show();
    }
};
} // namespace

int main(int argc, char **argv) {
    const bool automatic = argc == 3 && std::string(argv[1]) == "--auto";
    if (!automatic && argc != 2) return 2;
    Picker picker;
    picker.path = argv[argc - 1];
    if (!regular(picker.path)) return 2;
    if (automatic) {
        std::string err;
        if (!file::apps::open_file(picker.path, err, &picker.mime)) return 1;
        if (picker.mime.empty()) return 0;
        argc = 1;
    }
    if (!app::init(argc, argv, nullptr)) return 1;
    if (picker.mime.empty()) picker.mime = file::mime::for_file(picker.path);
    picker.choices = file::apps::handlers(picker.mime);
    picker.build();
    return app::run();
}
