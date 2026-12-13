// 하는 일: 설정 앱 페이지가 지켜야 할 모양이에요. 페이지 하나 = Page 를 이은 클래스 하나 + DS_SETTINGS_PAGE 한 줄.
//          앱(Ctx)은 페이지에 이동, 알림(토스트), 뒷단 부르기(call), 명령 돌리기(spawn)를 줘요.
// 부르는 곳: src/settings/pages/*.cpp (S3, S5, S6), app.cpp.
//
//   class Sound : public Page {
//       void build(ui::Box *body) override {
//           auto *r = key(body->add<ui::SettingsRow>(tr("출력 장치"), "", "speaker"), "snd-out");
//           ...
//       }
//       void shown() override { ctx->call("sound.state", {}, [this](const Json &r) { if (!alive()) return; ... }); }
//   };
//   DS_SETTINGS_PAGE("sound", Sound);
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "ui/controls.h"
#include "ui/window.h"

namespace ds::settings {
using sk::Json;
using sk::tr;

// What the app gives every page.
class Ctx {
public:
    virtual ~Ctx() = default;
    // win.go(page, key): another page (or a row of this one); page may be an alias ("wifi", "battery")
    virtual void navigate(std::string_view page, std::string_view row = {}) = 0;
    // win.toast(text, icon): icon "g:cross", "g:check", a glyph name or ""
    virtual void toast(const std::string &text, const std::string &icon = {}) = 0;
    virtual ui::Window *window() = 0;
    // win.call(name, args, cb): sb function "module.fn" (SB_FN) on a worker thread, cb on the UI thread.
    // An unknown name answers {"error": "unknown <name>"}.
    virtual void call(const std::string &fn, Json args, std::function<void(const Json &)> cb = {}) = 0;
    // sys.spawn(id, argv) with procLine / procDone: a second spawn with a busy id is ignored (false)
    virtual bool spawn(const std::string &id, std::vector<std::string> argv,
                       std::function<void(std::string_view line)> line, std::function<void(int rc)> done) = 0;
    virtual bool busy(const std::string &spawn_id) const = 0;
    static bool cancelled(int rc) { return rc == 126 || rc == 127; }   // pkexec: the password prompt was closed
    // the user card / Accounts page changed the name or picture
    virtual void me_changed() = 0;
};

class Page {
public:
    virtual ~Page();
    // Fill the page (it sits in the app's scroll area, under the breadcrumb). Called once, at the first open.
    virtual void build(ui::Box *body) = 0;
    // Every time the page is opened (also the first time, after build): read the state again.
    virtual void shown() {}
    // Left for another page: stop watchers and timers.
    virtual void hidden() {}
    // Deep link page#key: the widget with that key (default: the newest one registered with key() that
    // still exists in the page). The app scrolls to it and flashes it (SettingsRow::highlight).
    virtual ui::Widget *find_key(std::string_view k);
    virtual void flash(ui::Widget *w);   // override for a key whose "flash" is an action (System: rename opens the dialog)

    Ctx *ctx = nullptr;
    std::string id;                           // registry id ("sound")
    ui::Box *body = nullptr;                  // set before build()

    // A row a deep link or a search result can jump to (QML `key:`). Returns w. Rows that are rebuilt
    // (lists) register again with the same key; the newest wins and a deleted one is skipped.
    template <class W> W *key(W *w, std::string k) {
        std::function<void()> fl;
        if constexpr (std::is_base_of_v<ui::SettingsRow, W>) fl = [w] { w->highlight(); };
        keys_.push_back({std::move(k), w, std::move(fl)});
        return w;
    }
    void forget_keys(std::string_view prefix = {});   // before rebuilding a list of keyed rows
    // A callback that may come after the page was destroyed (low memory tiers drop hidden pages):
    // capture `life()` and check it, or use guard(): cb runs only while the page lives.
    std::shared_ptr<bool> life() const { return life_; }
    template <class F> auto guard(F f) {
        std::weak_ptr<bool> w = life_;
        return [w, f](auto &&...a) { if (w.lock()) f(std::forward<decltype(a)>(a)...); };
    }
private:
    struct Key { std::string k; ui::Widget *w; std::function<void()> flash; };
    std::vector<Key> keys_;
    std::shared_ptr<bool> life_ = std::make_shared<bool>(true);
};

using PageFactory = Page *(*)();
struct PageReg { PageReg(const char *id, PageFactory f); };
PageFactory page_factory(std::string_view id);   // nullptr = not ported (yet)
} // namespace ds::settings

#define DS_SETTINGS_PAGE_CAT2(a, b) a##b
#define DS_SETTINGS_PAGE_CAT(a, b) DS_SETTINGS_PAGE_CAT2(a, b)
#define DS_SETTINGS_PAGE(id, Class)                                                            \
    static ::ds::settings::PageReg DS_SETTINGS_PAGE_CAT(ds_settings_page_, __LINE__)(           \
        id, []() -> ::ds::settings::Page * { return new Class; })
